use std::io::{self, Read, Write};
use std::process::{Child, Command, ExitCode, ExitStatus, Stdio};
use std::sync::Arc;
use std::sync::atomic::{AtomicBool, Ordering};
use std::thread;
use std::time::{Duration, Instant};

const CMD: &[&str] = &["/bin/echo", "hello from a child"];
const TIMEOUT: Duration = Duration::from_secs(2);
const OUT_CAP: usize = 64;
const ERR_CAP: usize = 64;

enum ProcResult {
    Exited(i32, Vec<u8>),
    Signaled,
    SpawnFailed,
    TimedOut,
    CapOver,
}

enum WaitOutcome {
    Done(ExitStatus),
    TimedOut,
    CapOver,
    Failed,
}

fn say(data: &[u8], code: u8) -> ExitCode {
    let mut out = io::stdout().lock();
    if out.write_all(data).is_err() || out.flush().is_err() {
        ExitCode::from(1)
    } else {
        ExitCode::from(code)
    }
}

fn valid_cmd(cmd: &[&str]) -> bool {
    !cmd.is_empty() && !cmd[0].is_empty() && cmd.iter().all(|a| !a.as_bytes().contains(&0))
}

fn read_capped<R: Read + Send + 'static>(
    r: R,
    cap: usize,
    over: Arc<AtomicBool>,
) -> thread::JoinHandle<Vec<u8>> {
    thread::spawn(move || {
        let mut buf = Vec::with_capacity(cap + 1);
        let _ = r.take((cap + 1) as u64).read_to_end(&mut buf);
        if buf.len() > cap {
            over.store(true, Ordering::Relaxed);
        }
        buf
    })
}

fn kill_reap(child: &mut Child) {
    let _ = child.kill();
    let _ = child.wait();
}

enum Poll {
    Done(ExitStatus),
    Pending,
    Err,
}

fn wait_bounded(child: &mut Child, over: &AtomicBool, deadline: Instant) -> WaitOutcome {
    std::iter::repeat_with(|| {
        if over.load(Ordering::Relaxed) {
            kill_reap(child);
            Some(WaitOutcome::CapOver)
        } else {
            let poll = child
                .try_wait()
                .map_or(Poll::Err, |opt| opt.map_or(Poll::Pending, Poll::Done));
            match poll {
                Poll::Done(st) => Some(WaitOutcome::Done(st)),
                Poll::Err => {
                    kill_reap(child);
                    Some(WaitOutcome::Failed)
                }
                Poll::Pending => {
                    let now = Instant::now();
                    if now >= deadline {
                        kill_reap(child);
                        Some(WaitOutcome::TimedOut)
                    } else {
                        thread::sleep(Duration::from_millis(5).min(deadline - now));
                        None
                    }
                }
            }
        }
    })
    .find_map(|o| o)
    .unwrap_or(WaitOutcome::Failed)
}

fn run_bounded(cmd: &[&str]) -> ProcResult {
    Command::new(cmd[0])
        .args(&cmd[1..])
        .stdin(Stdio::null())
        .stdout(Stdio::piped())
        .stderr(Stdio::piped())
        .spawn()
        .map_or(ProcResult::SpawnFailed, |mut child| {
            if let Some((stdout, stderr)) = child.stdout.take().zip(child.stderr.take()) {
                let over = Arc::new(AtomicBool::new(false));
                let out_h = read_capped(stdout, OUT_CAP, Arc::clone(&over));
                let err_h = read_capped(stderr, ERR_CAP, Arc::clone(&over));
                let outcome = wait_bounded(&mut child, &over, Instant::now() + TIMEOUT);
                let out = out_h.join().unwrap_or_default();
                let err = err_h.join().unwrap_or_default();
                match outcome {
                    WaitOutcome::CapOver => ProcResult::CapOver,
                    WaitOutcome::TimedOut => ProcResult::TimedOut,
                    WaitOutcome::Failed => ProcResult::SpawnFailed,
                    WaitOutcome::Done(status) => {
                        if out.len() > OUT_CAP || err.len() > ERR_CAP {
                            ProcResult::CapOver
                        } else {
                            status.code().map_or(ProcResult::Signaled, |code| {
                                ProcResult::Exited(code, out)
                            })
                        }
                    }
                }
            } else {
                kill_reap(&mut child);
                ProcResult::SpawnFailed
            }
        })
}

fn main() -> ExitCode {
    if !valid_cmd(CMD) {
        say(b"bad command\n", 2)
    } else {
        match run_bounded(CMD) {
            ProcResult::Exited(code, out) => {
                let mut msg = format!("exit {code}: ").into_bytes();
                msg.extend_from_slice(&out);
                say(&msg, 0)
            }
            ProcResult::Signaled => say(b"killed by a signal\n", 1),
            ProcResult::SpawnFailed => say(b"spawn failed\n", 1),
            ProcResult::TimedOut => say(b"timed out\n", 1),
            ProcResult::CapOver => say(b"output over the cap\n", 1),
        }
    }
}

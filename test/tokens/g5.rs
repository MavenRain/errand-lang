use std::io::{self, Read, Write};
use std::ops::ControlFlow;
use std::process::ExitCode;

const CAP: usize = 32;

struct State {
    buf: Vec<u8>,
    dropping: bool,
    kept: u64,
}

fn write_line(out: &mut impl Write, data: &[u8]) {
    let _ = out.write_all(data);
    let _ = out.write_all(b"\n");
    let _ = out.flush();
}

fn keep(out: &mut impl Write, st: &mut State) {
    if !st.buf.is_empty() {
        st.kept += 1;
        let mut msg = format!("{}: ", st.kept).into_bytes();
        msg.extend_from_slice(&st.buf);
        write_line(out, &msg);
    }
}

fn feed_byte(out: &mut impl Write, st: &mut State, b: u8) {
    match () {
        () if st.dropping && b == b'\n' => st.dropping = false,
        () if st.dropping => {}
        () if b == b'\n' => {
            keep(out, st);
            st.buf.clear();
        }
        () if st.buf.len() == CAP => {
            st.buf.clear();
            st.dropping = true;
            write_line(out, b"skip: line over 32 bytes");
        }
        () => st.buf.push(b),
    }
}

fn main() -> ExitCode {
    let mut stdin = io::stdin().lock();
    let mut out = io::stdout().lock();
    let mut chunk = [0u8; 4096];
    let mut st = State {
        buf: Vec::with_capacity(CAP),
        dropping: false,
        kept: 0,
    };

    let end_code = match std::iter::repeat(()).try_fold((), |(), ()| {
        stdin.read(&mut chunk).map_or_else(
            |e| {
                if e.kind() == io::ErrorKind::Interrupted {
                    ControlFlow::Continue(())
                } else {
                    let code = if e.raw_os_error() == Some(9) { 2 } else { 3 };
                    ControlFlow::Break(code)
                }
            },
            |n| {
                if n == 0 {
                    if !st.dropping && !st.buf.is_empty() {
                        keep(&mut out, &mut st);
                    }
                    ControlFlow::Break(0u8)
                } else {
                    chunk[..n].iter().for_each(|&b| feed_byte(&mut out, &mut st, b));
                    ControlFlow::Continue(())
                }
            },
        )
    }) {
        ControlFlow::Break(code) => code,
        ControlFlow::Continue(()) => 0,
    };

    write_line(&mut out, format!("kept {}", st.kept).as_bytes());
    ExitCode::from(end_code)
}

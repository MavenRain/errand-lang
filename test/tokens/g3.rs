use std::env;
use std::fs::File;
use std::io::{self, Read, Write};
use std::os::unix::ffi::OsStrExt;
use std::process::ExitCode;

const CAP: usize = 16;

fn say(data: &[u8], code: u8) -> ExitCode {
    let mut out = io::stdout().lock();
    if out.write_all(data).is_err() || out.flush().is_err() {
        ExitCode::from(1)
    } else {
        ExitCode::from(code)
    }
}

fn read_capped(path: &std::ffi::OsStr) -> ExitCode {
    File::open(path)
        .and_then(|file| {
            let mut buf = Vec::with_capacity(CAP + 1);
            file.take((CAP + 1) as u64)
                .read_to_end(&mut buf)
                .map(|_| buf)
        })
        .map_or_else(
            |_| say(b"read failed\n", 1),
            |buf| {
                if buf.len() > CAP {
                    say(b"capOver: the file is larger than 16 bytes\n", 3)
                } else {
                    say(&buf, 0)
                }
            },
        )
}

fn main() -> ExitCode {
    env::args_os().nth(1).map_or_else(
        || say(b"usage: g3 PATH\n", 2),
        |arg| {
            let raw = arg.as_bytes();
            if raw.is_empty() || raw.contains(&0) {
                say(b"bad path\n", 2)
            } else {
                read_capped(&arg)
            }
        },
    )
}

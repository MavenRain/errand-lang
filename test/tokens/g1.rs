use std::io::{self, Write};
use std::process::ExitCode;

fn sum_squares(n: i64) -> Option<i64> {
    (1..=n).try_fold(0i64, |acc, i| {
        i.checked_mul(i).and_then(|sq| acc.checked_add(sq))
    })
}

fn main() -> ExitCode {
    sum_squares(10).map_or(ExitCode::from(1), |ans| {
        let mut out = io::stdout().lock();
        if writeln!(out, "{ans}").is_err() || out.flush().is_err() {
            ExitCode::from(1)
        } else {
            ExitCode::SUCCESS
        }
    })
}

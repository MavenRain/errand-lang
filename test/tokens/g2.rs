use std::io::{self, Write};
use std::ops::ControlFlow;
use std::process::ExitCode;

const INPUT: &str = "{\"name\": \" errand \", \"count\": 41}";

enum Json {
    Str(String),
    Int(i64),
    Obj(Vec<(String, Json)>),
    Other,
}

struct Parser<'a> {
    b: &'a [u8],
    i: usize,
}

impl<'a> Parser<'a> {
    fn skip_ws(&mut self) {
        let n = self.b[self.i..]
            .iter()
            .take_while(|c| matches!(c, b' ' | b'\t' | b'\r' | b'\n'))
            .count();
        self.i += n;
    }

    fn peek(&self) -> Option<u8> {
        self.b.get(self.i).copied()
    }

    fn next_byte(&mut self) -> Option<u8> {
        let c = self.peek()?;
        self.i += 1;
        Some(c)
    }

    fn take_digits(&mut self) -> usize {
        let n = self.b[self.i..]
            .iter()
            .take_while(|c| c.is_ascii_digit())
            .count();
        self.i += n;
        n
    }

    fn parse_esc(&mut self) -> Option<char> {
        match self.next_byte()? {
            b'"' => Some('"'),
            b'\\' => Some('\\'),
            b'/' => Some('/'),
            b'b' => Some('\x08'),
            b'f' => Some('\x0c'),
            b'n' => Some('\n'),
            b'r' => Some('\r'),
            b't' => Some('\t'),
            b'u' => {
                let hex = std::str::from_utf8(self.b.get(self.i..self.i + 4)?).ok()?;
                let ch = u32::from_str_radix(hex, 16).ok().and_then(char::from_u32)?;
                self.i += 4;
                Some(ch)
            }
            _ => None,
        }
    }

    fn parse_str(&mut self) -> Option<String> {
        self.next_byte().filter(|&c| c == b'"')?;
        match std::iter::repeat(()).try_fold(String::new(), |mut s, ()| {
            self.next_byte().map_or(ControlFlow::Break(None), |c| match c {
                b'"' => ControlFlow::Break(Some(s)),
                b'\\' => self.parse_esc().map_or(ControlFlow::Break(None), |ch| {
                    s.push(ch);
                    ControlFlow::Continue(s)
                }),
                0x00..=0x1f => ControlFlow::Break(None),
                _ => {
                    s.push(c as char);
                    ControlFlow::Continue(s)
                }
            })
        }) {
            ControlFlow::Break(res) => res,
            ControlFlow::Continue(_) => None,
        }
    }

    fn parse_num(&mut self) -> Option<Json> {
        let start = self.i;
        if self.peek() == Some(b'-') {
            self.i += 1;
        }
        let int_ok = match self.peek()? {
            b'0' => {
                self.i += 1;
                true
            }
            b'1'..=b'9' => self.take_digits() > 0,
            _ => false,
        };
        if !int_ok {
            None
        } else {
            let frac = if self.peek() == Some(b'.') {
                self.i += 1;
                (self.take_digits() > 0).then_some(true)
            } else {
                Some(false)
            }?;
            let exp = if matches!(self.peek(), Some(b'e' | b'E')) {
                self.i += 1;
                if matches!(self.peek(), Some(b'+' | b'-')) {
                    self.i += 1;
                }
                (self.take_digits() > 0).then_some(true)
            } else {
                Some(false)
            }?;
            if frac || exp {
                Some(Json::Other)
            } else {
                std::str::from_utf8(&self.b[start..self.i])
                    .ok()
                    .and_then(|t| t.parse::<i64>().ok())
                    .map(Json::Int)
            }
        }
    }

    fn parse_obj(&mut self) -> Option<Json> {
        self.i += 1;
        self.skip_ws();
        if self.peek() == Some(b'}') {
            self.i += 1;
            Some(Json::Obj(Vec::new()))
        } else {
            match std::iter::repeat_with(|| {
                self.skip_ws();
                let k = self.parse_str()?;
                self.skip_ws();
                self.next_byte().filter(|&c| c == b':')?;
                let v = self.parse_val()?;
                self.skip_ws();
                let sep = self.next_byte()?;
                Some((k, v, sep))
            })
            .try_fold(Vec::new(), |mut pairs, item| {
                item.map_or(ControlFlow::Break(None), |(k, v, sep)| {
                    pairs.push((k, v));
                    match sep {
                        b',' => ControlFlow::Continue(pairs),
                        b'}' => ControlFlow::Break(Some(Json::Obj(pairs))),
                        _ => ControlFlow::Break(None),
                    }
                })
            }) {
                ControlFlow::Break(res) => res,
                ControlFlow::Continue(_) => None,
            }
        }
    }

    fn parse_arr(&mut self) -> Option<Json> {
        self.i += 1;
        self.skip_ws();
        if self.peek() == Some(b']') {
            self.i += 1;
            Some(Json::Other)
        } else {
            match std::iter::repeat_with(|| {
                self.parse_val()?;
                self.skip_ws();
                self.next_byte()
            })
            .try_fold((), |(), sep| {
                sep.map_or(ControlFlow::Break(None), |c| match c {
                    b',' => ControlFlow::Continue(()),
                    b']' => ControlFlow::Break(Some(Json::Other)),
                    _ => ControlFlow::Break(None),
                })
            }) {
                ControlFlow::Break(res) => res,
                ControlFlow::Continue(()) => None,
            }
        }
    }

    fn parse_val(&mut self) -> Option<Json> {
        self.skip_ws();
        self.peek().and_then(|c| match c {
            b'"' => self.parse_str().map(Json::Str),
            b'{' => self.parse_obj(),
            b'[' => self.parse_arr(),
            b't' if self.b[self.i..].starts_with(b"true") => {
                self.i += 4;
                Some(Json::Other)
            }
            b'f' if self.b[self.i..].starts_with(b"false") => {
                self.i += 5;
                Some(Json::Other)
            }
            b'n' if self.b[self.i..].starts_with(b"null") => {
                self.i += 4;
                Some(Json::Other)
            }
            b'-' | b'0'..=b'9' => self.parse_num(),
            _ => None,
        })
    }
}

fn parse_json(src: &str) -> Option<Json> {
    let mut p = Parser {
        b: src.as_bytes(),
        i: 0,
    };
    let v = p.parse_val()?;
    p.skip_ws();
    (p.i == p.b.len()).then_some(v)
}

fn field<'a>(j: &'a Json, key: &str) -> Option<&'a Json> {
    match j {
        Json::Obj(pairs) => pairs.iter().rev().find(|(k, _)| k == key).map(|(_, v)| v),
        Json::Str(_) | Json::Int(_) | Json::Other => None,
    }
}

fn as_str(j: &Json) -> Option<&str> {
    match j {
        Json::Str(s) => Some(s.as_str()),
        Json::Int(_) | Json::Obj(_) | Json::Other => None,
    }
}

fn as_int(j: &Json) -> Option<i64> {
    match j {
        Json::Int(n) => Some(*n),
        Json::Str(_) | Json::Obj(_) | Json::Other => None,
    }
}

fn report(j: &Json) -> String {
    field(j, "name").and_then(as_str).map_or_else(
        || String::from("no name"),
        |name| {
            field(j, "count")
                .and_then(as_int)
                .and_then(|n| n.checked_add(1))
                .map_or_else(
                    || String::from("no count"),
                    |next| format!("{} {next}", name.trim().to_ascii_uppercase()),
                )
        },
    )
}

fn main() -> ExitCode {
    let line = parse_json(INPUT).map_or_else(
        || String::from("bad json\n"),
        |j| format!("{}\n", report(&j)),
    );
    let mut out = io::stdout().lock();
    if out.write_all(line.as_bytes()).is_err() || out.flush().is_err() {
        ExitCode::from(1)
    } else {
        ExitCode::SUCCESS
    }
}

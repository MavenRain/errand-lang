# Text patterns (B4)

Group B4 replaces classic regular expression syntax with a compositional
`Pattern A` combinator vocabulary defined by denotation (USER ruling Q-S4-8,
settled by Q-S4-9 to Q-S4-20; working answers Q-S4-21 and Q-S4-22).

There is no regex syntax, no regex literal, and no `RegexErr` error family
(PLAN R1 row E-5). A `Pattern A` is a total value built by function
application (Q-S4-10). Every match finishes in linear time with no
backtracking (E-8).

## 1. Meaning (four layers)

The alphabet is the set of Unicode scalar values (`Text` is valid UTF-8).
A text `w` with `n` code points has positions `0` through `n`, using the
same code point index unit as `textSlice` and `textFind`.

- Layer L (language): `L(p)` is a set of texts. For a pattern with no
  position test, this is the regular language denoted by `p`.
- Layer C (context): for each text `w`, `C(p, w)` is a binary relation on
  the positions `0..n` of `w`. The pair `(i, j)` is in `C(p, w)` when `p`
  matches the slice `w[i..j]` in context. `then` is relation composition,
  `or` is union, `zeroOrMore` is reflexive transitive closure, `empty` is
  the identity relation, and `nothing` is the empty relation. Each test
  (anchor, word boundary, or lookaround) is a subset of the identity
  relation. Thus patterns form a Kleene algebra with tests, and
  `L(p) = { w | (0, n) in C(p, w) }`.
- Layer V (values): `Pattern A` denotes a set `V(p, w)` of triples
  `(i, j, a)` with `a : A`. `Pattern` is an applicative functor with choice
  and no monadic bind, so the recognized languages stay regular. Forgetting
  `a` recovers Layer C.
- Layer P (preference): `P(p, w, i)` is the finite list of `(j, a)` parses
  from Layer V that start at `i`, ordered by preference. `or` appends
  (left branch first). `then` orders by the left parse, then by the right
  parse. `zeroOrMore p` prefers more iterations; `zeroOrMoreFewest p`
  prefers fewer iterations. Under working answer Q-S4-21 (a), unbounded
  loops (`zeroOrMore`, `oneOrMore` tail, `atLeast` tail, and their `Fewest`
  forms) drop 0-width iterations so the parse list stays finite, while
  mandatory lower-bound copies and bounded `between` extras may match empty
  (empty-code bodies yield `hi` copies for greedy `between` and `lo` copies
  for `betweenFewest` and unbounded forms so `p or nothing = p` holds).
  Forgetting the list order recovers Layer V.

## 2. Types

All three B4 types live in the C core (Q-S4-1 (a), Q-S4-20 (a)). `Found A`
and `Piece A` are C-core types so Rule R1 (`REFUSE_CELL`) stays unchanged
and the record projections take no explicit type argument.

| Type | Constructors and eliminators | Meaning |
|---|---|---|
| `Pattern A` | opaque carrier built by the combinators below | A total text pattern yielding values of type `A` |
| `Found A` | `found : Nat -> Nat -> A -> Found A`; `foundStart : Found A -> Nat`; `foundEnd : Found A -> Nat`; `foundValue : Found A -> A` | One match at code point span `[foundStart, foundEnd)` with value `foundValue`; the matched text is `textSlice w (foundStart f) (foundEnd f)` |
| `Piece A` | `pieceGap : Text -> Piece A`; `pieceHit : Found A -> Piece A`; eliminated with `fold` | One item of a `patScan` decomposition: an unmatched gap or a hit |

## 3. Vocabulary

Combinators use bare names; `patPure`, `patMap`, and the 10 text functions
use the `pat` prefix (Q-S4-9). Calls use function application only
(Q-S4-10).

| Name | Type | Meaning (and regex counterpart) |
|---|---|---|
| `nothing`, `empty` | `Pattern Unit` | Empty language; empty text `""` |
| `literal` | `Text -> Pattern Unit` | Exact text match (`re.escape`, `rg -F`) |
| `anyChar`, `notNewline` | `Pattern Unit` | Any single code point (`(?s).`); any code point except `\n` (`.`) |
| `digit`, `letter`, `whitespace`, `wordChar` | `Pattern Unit` | ASCII sets: `0-9`, `A-Za-z`, `" \t\n\u{0b}\u{0c}\r"`, `A-Za-z0-9_` (Q-S4-13) |
| `oneOf` | `Text -> Pattern Unit` | Any single code point that occurs in the text (`[abc]`) |
| `inRange` | `Text -> Text -> Pattern Unit` | Single code point `c` with `a <= c <= b` (`[a-f]`); each argument must be a 1-code-point `Text` literal (Q-S4-11) |
| `anyCharExcept` | `Pattern A -> Pattern Unit` | Derived meaning `then (notAhead p) anyChar` (`[^...]`, `\D`, `\W`, `\S`; Q-S4-12) |
| `then` | `Pattern A -> Pattern B -> Pattern (Prod A B)` | Sequence returning both values |
| `thenSkip` | `Pattern A -> Pattern B -> Pattern A` | Sequence keeping the left value |
| `skipThen` | `Pattern A -> Pattern B -> Pattern B` | Sequence keeping the right value |
| `or` | `Pattern A -> Pattern A -> Pattern A` | Ordered choice, left branch first (`a\|b`) |
| `zeroOrMore`, `oneOrMore` | `Pattern A -> Pattern (List A)` | Greedy repetition (`*`, `+`) |
| `optional` | `Pattern A -> Pattern (Option A)` | Greedy optional match (`?`) |
| `exactly`, `atLeast` | `Nat -> Pattern A -> Pattern (List A)` | Exact count (`{n}`) and greedy lower-bounded repetition (`{n,}`) |
| `between` | `Nat -> Nat -> Pattern A -> Pattern (List A)` | Greedy bounded repetition (`{m,n}`) |
| `zeroOrMoreFewest`, `oneOrMoreFewest`, `optionalFewest`, `atLeastFewest`, `betweenFewest` | same types as the greedy forms | Lazy repetition preferring fewer matches (`*?`, `+?`, `??`, `{n,}?`, `{m,n}?`) |
| `textStart`, `textEnd` | `Pattern Unit` | Start (`i = 0`) and strict end (`i = n`) of text (`\A`, `\Z`; Q-S4-19) |
| `lineStart`, `lineEnd` | `Pattern Unit` | Start and end of line (`^`, `$` with flag `m`) |
| `wordBoundary`, `notWordBoundary` | `Pattern Unit` | ASCII `wordChar` boundary (`\b`, `\B`) |
| `ahead`, `notAhead`, `behind`, `notBehind` | `Pattern A -> Pattern Unit` | Positive and negative lookahead and lookbehind tests (Q-S4-14) |
| `ignoreCase` | `Pattern A -> Pattern A` | ASCII case-closure homomorphism (Q-S4-13, Q-S4-22 (a); flag `i`) |
| `patPure` | `A -> Pattern A` | Matches empty text and yields the given value |
| `patMap` | `(A -> B) -> Pattern A -> Pattern B` | Transforms the value of the selected parse |
| `matched` | `Pattern A -> Pattern Text` | Yields the matched substring (replaces capture groups) |
| `span` | `Pattern A -> Pattern (Prod Nat Nat)` | Yields the code point `(start, end)` pair (`m.span()`) |

Vocabulary rules:

- `inRange a b`: the checker requires two `Text` literals of exactly 1
  code point each (refused with `PAT_RANGE` otherwise, Q-S4-11). When
  `a > b`, the range matches nothing. Use `oneOf` for dynamic character sets.
- `anyCharExcept p`: when `p` is a character set, the engine compiles a
  single complement-set instruction.
- `ignoreCase p`: under working answer Q-S4-22 (a), case closure
  distributes inside `anyCharExcept` and lookarounds and expands ASCII
  letters in literals, `oneOf`, and `inRange` before complement or negation
  (so `ignoreCase (anyCharExcept (literal "a"))` rejects both `"a"` and
  `"A"`, matching Python `re.IGNORECASE` and `rg -i`). Non-ASCII code
  points stay unchanged.
- No `exactlyFewest`: a fixed repetition count has only one length, so it
  equals `exactly`.
- Python `$` without flag `m` (Q-S4-19): `textEnd` stays strict (`i = n`).
  To match before an optional final newline, write
  `thenSkip (optional (literal "\n")) textEnd`.

## 4. Functions on `Text`

Every text function is total and takes the pattern first and the input text
last (E-4).

| Name | Type | Meaning |
|---|---|---|
| `patMatchWhole` | `Pattern A -> Text -> Option A` | Value of the first parse in `P(p, w, 0)` with `j = n` |
| `patMatchPrefix` | `Pattern A -> Text -> Option (Found A)` | First parse in `P(p, w, 0)` |
| `patFind` | `Pattern A -> Text -> Option (Found A)` | First parse at the smallest `i` where `P(p, w, i)` is non-empty |
| `patContains` | `Pattern A -> Text -> Bool` | `true` when `patFind p w` yields `some` |
| `patScan` | `Pattern A -> Text -> List (Piece A)` | Left-to-right non-overlapping decomposition of `w` into gaps and hits |
| `patFindAll` | `Pattern A -> Text -> List (Found A)` | All `pieceHit` items from `patScan p w` |
| `patReplaceAll` | `Pattern A -> (A -> Text) -> Text -> Text` | Replaces every hit from `patScan p w` with `f (foundValue h)` |
| `patReplaceFirst` | `Pattern A -> (A -> Text) -> Text -> Text` | Replaces only the first hit with `f (foundValue h)` |
| `patSplit` | `Pattern A -> Text -> List Text` | Gap texts from `patScan p w` (preserving empty gaps between adjacent hits) |
| `patCount` | `Pattern A -> Text -> Nat` | Number of hits in `patScan p w` |

Scan rule: start at `s = 0`; run `patFind` from `s`; emit the gap `[s, i)`
and the hit `[i, j)`; advance `s` to `j`, or to `i + 1` when the match is
empty (`i = j`). Law: joining the gap texts and matched hit slices in order
equals `w`.

## 5. Laws and Layer P counter-vectors

- Layers L and C satisfy the Kleene algebra laws (`or` is associative,
  commutative, idempotent, with identity `nothing`; `then` is associative,
  with identity `empty`, annihilated by `nothing`; both distributive laws;
  star laws) and the Boolean test laws (tests commute, are idempotent, and
  have a complement).
- Layer V satisfies the functor (`patMap`) and applicative (`patPure`,
  `then`) laws.
- Layer P keeps associativity and idempotence of `or` (identity `nothing`),
  associativity of `then` (identity `empty`, annihilated by `nothing`), and
  right distributivity `(p or q) then r = (p then r) or (q then r)`.
- Two Kleene algebra laws hold only when preference order is forgotten.
  `test/eval/b4-laws.lang t_layer_p_counter_vectors` pins one counter-vector
  for each:
  1. Commutativity of `or` fails in Layer P: on `"ab"`,
     `patMatchPrefix (matched (or (literal "a") (literal "ab"))) "ab"`
     matches span `(0, 1)` (`"a"`), whereas
     `or (literal "ab") (literal "a")` matches span `(0, 2)` (`"ab"`).
  2. Left distributivity fails in Layer P: with
     `pAab = or (literal "a") (literal "ab")`, on `"abc"`,
     `patMatchPrefix (matched (then pAab (or (literal "c") (literal "b")))) "abc"`
     matches span `(0, 2)` (`"ab"`), whereas
     `or (then pAab (literal "c")) (then pAab (literal "b"))` matches span
     `(0, 3)` (`"abc"`).

## 6. Outside the vocabulary

- Backreferences (Q-S4-17): omitted because they leave the regular
  languages and break linear-time matching. Replace them with a finite `or`
  of the allowed values, or extract with `matched` and compare the `Text`
  values in guest code (`test/eval/b4-values.lang t_backref_replacements`).
- Run-time regex text decoding (Q-S4-18): no decode function in S4 and no
  `RegexErr` family. Dynamic text enters through `literal` and `oneOf`, and
  a `Pattern A` is a normal value that functions can take and return.
- Resource bounds (Q-S4-15): no static bound on repetition counts and no
  error arm. Patterns run under the host fuel (`EVAL_FUEL`) and arena
  (`ARENA_LIMIT_BYTES`) limits. Character-set repetitions compile to
  `REP_CS` so large bounds such as `between 0 4600` pass within the gate
  limits (`test/eval/b4-laws.lang t_between_4600_set`,
  `test/eval/b4-values.lang t_rep_cs_values_adversarial`).

## 7. Implementation and verification

`src/front/pattern.h` and `src/front/pattern.c` implement a two-phase
engine:

1. Phase 1 compiles the pattern to a Pike VM program and runs ordered
   threads over the UTF-8 code points of the input. Lookaround tests are
   precomputed in one pass each (forward for `behind`, backward for
   `ahead`, inner tests first). `patContains`, `patCount`, and `patSplit`
   use Phase 1 only.
2. Phase 2 (`pat_match_value`) short-circuits static top-level patterns
   (`matched`, `span`, `patPure`, and unit leaves) and otherwise runs an
   anchored trace pass over the winning span `[start, end)` to construct
   the typed Layer V value. Each `patMap` callback runs once, on the
   selected parse only.

Verification covers `test/eval/b4-laws.lang`, `test/eval/b4-values.lang`,
and `test/eval/b4-corpus.lang` (all 142 mapped census classes from the S4
U5a regex corpus census plus 25 ruled classes), `test/db/s4-b4.lang`,
`test/ir/b4-pattern.lang`, and 12 B4 mutants in S4 U7 (12 of 12 killed).
Mutants `p02` and `p04`, killed by `test/eval/b4-laws.lang t_derived_laws`,
cover the greedy order and the lower count bound of `REP_CS`. A separate
multi-entry check for 1 start with many entry positions into the same
`REP_CS` remains open (`docs/PLAN.md` section 9).

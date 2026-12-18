
-- Keep all fixture handling outside the production hook. The runner
-- appends this file after the port definitions and the diff helpers.
def HookInput : Type 0 := Prod (Option Bytes) (Prod Bytes FullReply)

def HookFixture : Type 0 := Prod (Prod Text Text) HookInput

def HookCounts : Type 0 := Prod Int Int

def HookStep : Type 0 := Sum ExitCode HookCounts

def suiteJson : Text -> Option Json := fun (s : Text) => resultCase JsonErr Json (Option Json) (fun (_ : JsonErr) => none) (fun (j : Json) => some j) (jsonParse s)

def suiteField : Json -> Text -> Option Text := fun (j : Json) (key : Text) => jField Text key jsonAsText j

def suitePart : Json -> Text -> Text := fun (j : Json) (key : Text) => option "" (fun (s : Text) => s) (suiteField j key)

-- With a closing part, repeat each part up to 262144 times.
-- Without one, repeat the opening part up to 65536 times.
-- In that case, the opening part must not start with "[".
-- Limit each expanded part to 8388608 bytes.
def suiteGrow : Int -> Text -> Text := fun (n : Int) (s : Text) => boolIf (intLt (natToInt (textLen s)) n) (fun (v : Text) => textConcat v v) (fun (v : Text) => v) s

def suiteFill : Int -> Text -> Option Text := fun (n : Int) (s : Text) => boolIf (intLe (intMul n (natToInt (textByteLen s))) 8388608) (fun (k : Int) => map (fun (m : Nat) => textSlice (fold (suiteGrow k) s 18) 0 m) (intToNat k)) (fun (_ : Int) => none) (intMul n (natToInt (textLen s)))

def suiteRunSize : Json -> Int -> Bool := fun (j : Json) (n : Int) => (fun (op cl : Text) => boolAnd (boolAnd (intLe 0 n) (intLt 0 (natToInt (textLen op)))) (boolIf (textEq cl "") (boolAnd (intLe n 65536) (boolIf (textStartsWith "[" op) false true)) (intLe n 262144))) (suitePart j "open") (suitePart j "close")

def suiteRepeat : Json -> Int -> Option Bytes := fun (j : Json) (n : Int) => boolIf (suiteRunSize j n) (fun (_ : Unit) => bind (suiteFill n (suitePart j "open")) (fun (a : Text) => map (fun (b : Text) => textToBytes "{a}{suitePart j "core"}{b}") (suiteFill n (suitePart j "close")))) (fun (_ : Unit) => none) unit

def suiteMiddle : Json -> Option Bytes := fun (j : Json) => option (fun (_ : Unit) => bind (jField Int "n" jsonAsInt j) (suiteRepeat j)) (fun (hex : Text) (_ : Unit) => hexDecode hex) (suiteField j "hex") unit

def suiteData : Json -> Option Bytes := fun (j : Json) => option (fun (_ : Unit) => map (fun (raw : Bytes) => bytesConcat (textToBytes (suitePart j "left")) (bytesConcat raw (textToBytes (suitePart j "right")))) (suiteMiddle j)) (fun (s : Text) (_ : Unit) => some (textToBytes s)) (suiteField j "stdin") unit

def fullData : Text -> Option Bytes := fun (s : Text) => bind (suiteJson s) suiteData

def suiteArgv : Option Bytes -> List Bytes -> List Bytes := fun (sw : Option Bytes) (cmd : List Bytes) => listAppend [b"/usr/bin/env", b"-i", b"PATH=/opt/homebrew/bin:/usr/bin:/bin"] (option cmd (fun (s : Bytes) => cons (bytesConcat b"CLAUDE_RGSD_REWRITE=" s) cmd) sw)

def suiteError : Bool -> Nat -> Bytes -> Bool := fun (old : Bool) (code : Nat) (err : Bytes) => boolIf (boolAnd old (natEqB code 1)) (option false (fun (s : Text) => patContains (literal "AttributeError") s) (bytesToText err)) (bytesEq b"" err)

def suiteSwitch : Json -> Option (Option Bytes) := fun (j : Json) => option (some (miss Bytes)) (fun (x : Json) => map (fun (s : Text) => some (textToBytes s)) (jsonAsText x)) (jsonField j "switch")

def suiteStatus : Text -> Int -> Option ExitCode := fun (mode : Text) (rc : Int) => boolIf (intEq rc 0) (some (exitCodeOf 0)) (boolIf (boolAnd (textEq mode "hook-silent") (intEq rc 1)) (some (exitCodeOf 1)) none)

def suiteWant : Json -> Text -> Option FullReply := fun (j : Json) (mode : Text) => bind (bind (jField Int "exit" jsonAsInt j) (suiteStatus mode)) (fun (code : ExitCode) => bind (suiteField j "stdout") (fun (s : Text) => (fun (b : Bytes) => boolIf (matchHook mode b b) (some (pair code b)) none) (textToBytes s)))

def suiteFields : Json -> Json -> Option HookFixture := fun (c r : Json) => (fun (id mode : Text) => boolIf (boolOr (textEq id "") (boolIf (textEq id (suitePart r "id")) false true)) (fun (_ : Unit) => none) (fun (_ : Unit) => bind (suiteWant r mode) (fun (want : FullReply) => bind (suiteSwitch c) (fun (sw : Option Bytes) => map (fun (raw : Bytes) => pair (pair id mode) (pair sw (pair raw want))) (suiteData c)))) unit) (suitePart c "id") (suitePart c "mode")

def suiteCells : List Text -> Option HookFixture := fun (xs : List Text) => boolIf (natEqB (listLen xs) 2) (bind (bind (listGet xs 0) suiteJson) (fun (c : Json) => bind (bind (listGet xs 1) suiteJson) (suiteFields c))) none

def suiteRow : Text -> Option HookFixture := fun (s : Text) => suiteCells (textSplit "\t" s)

def inspectRow : Text -> Option HookInput := fun (s : Text) => map (fun (row : HookFixture) => second row) (suiteRow s)
-- Keep the direct input, invalid bytes and generated inputs distinct.
def lawFullData : Path (List (Option Bytes)) (map fullData ["\{\"stdin\":\"a\\n\"}", "\{\"left\":\"[\",\"hex\":\"ff\",\"right\":\"]\"}", "\{\"hex\":\"fg\"}", "\{\"n\":2,\"open\":\"[\",\"close\":\"]\",\"core\":\"null\"}", "\{\"n\":-1,\"core\":\"\"}", "\{\"n\":130778,\"open\":\"a\"}", "\{\"n\":130777,\"open\":\"{sampleScanBlock "Z"}\"}", "\{}"]) [some b"a\n", some b"[\xff]", none, some b"[[null]]", none, none, none, none] := refl

-- Only the runner supplies a program path. Never take a command,
-- environment name or argument from a fixture.
def lawHookLaunch : Path (List (List Bytes)) (map (fun (sw : Option Bytes) => suiteArgv sw [b"child"]) [none, some b"", some b"0", some b"a b"]) [[b"/usr/bin/env", b"-i", b"PATH=/opt/homebrew/bin:/usr/bin:/bin", b"child"], [b"/usr/bin/env", b"-i", b"PATH=/opt/homebrew/bin:/usr/bin:/bin", b"CLAUDE_RGSD_REWRITE=", b"child"], [b"/usr/bin/env", b"-i", b"PATH=/opt/homebrew/bin:/usr/bin:/bin", b"CLAUDE_RGSD_REWRITE=0", b"child"], [b"/usr/bin/env", b"-i", b"PATH=/opt/homebrew/bin:/usr/bin:/bin", b"CLAUDE_RGSD_REWRITE=a b", b"child"]] := refl

def lawHookPair : Path (List (Option (Prod (Option Bytes) (Prod Bytes FullReply)))) ((fun (r : Text) => map inspectRow ["\{\"id\":\"x\",\"mode\":\"hook-silent\",\"stdin\":\"q\"}\t{r}", "\{\"id\":\"x\",\"mode\":\"hook-silent\",\"switch\":\"0\",\"stdin\":\"q\"}\t{r}", "\{\"id\":\"y\",\"mode\":\"hook-silent\",\"stdin\":\"q\"}\t{r}", "\{\"id\":\"x\",\"mode\":\"hook-json\",\"stdin\":\"q\"}\t{r}", "\{\"id\":\"x\",\"mode\":\"hook-silent\",\"stdin\":\"q\"}\t{r}\t{r}", "\{\"id\":\"x\",\"mode\":\"hook-silent\",\"stdin\":\"q\"}\t\{\"id\":\"x\",\"exit\":2,\"stdout\":\"\"}"]) "\{\"id\":\"x\",\"exit\":0,\"stdout\":\"\"}") [some (pair none (pair b"q" (pair (exitCodeOf 0) b""))), some (pair (some b"0") (pair b"q" (pair (exitCodeOf 0) b""))), none, none, none, none] := refl

-- Preserve the exception boundary for a non-object root. Check the
-- code, stdout and the diagnostic class of the reference separately.
def lawHookProcess : Path (List Bool) (map (fun (p : Prod Bool Bytes) => suiteError (first p) 1 (second p)) [pair true b"AttributeError", pair true b"", pair true b"Timeout", pair false b"AttributeError", pair false b""]) [true, false, false, false, true] := refl

def suiteCompare : Text -> FullReply -> FullReply -> Option Text := fun (mode : Text) (want got : FullReply) => boolIf (natEqB (exitCodeNat (first want)) (exitCodeNat (first got))) (boolIf (matchHook mode (second got) (second want)) none (some "stdout")) (some "exit")

def suiteVerdict : Text -> FullReply -> WireReply -> Option Text := fun (mode : Text) (want : FullReply) (r : WireReply) => either (fun (_ : WireGap) => some "reader") (either (fun (_ : Text) => some "analysis") (suiteCompare mode want)) r

-- Compare the complete result of each process independently against
-- the same saved observation. Never run a command from the request.
def suiteChild : Bool -> Text -> FullReply -> ProcResult -> Option Text := fun (old : Bool) (mode : Text) (want : FullReply) (r : ProcResult) => fold (fun (rc : Nat) (out err : Bytes) => boolIf (natEqB rc (exitCodeNat (first want))) (boolIf (suiteError old rc err) (boolIf (matchHook mode out (second want)) none (some "stdout")) (some "stderr")) (some "exit")) (fun (_ : Nat) (_ _ : Bytes) => some "signal") (fun (_ : FsErr) => some "spawn") (fun (_ _ : Bytes) => some "timeout") (some "output limit") r

-- At 130776 open containers, the reference can return silence or
-- the same bytes as at 130775. The port must always return silence.
-- Pin the exact input, switch and second reference output. Keep the
-- exit code, stderr and all other rows under the usual checks.
def depthWitness : Text -> Option Bytes -> Option Text := fun (id : Text) (sw : Option Bytes) => bind sw (fun (s : Bytes) => boolIf (boolAnd (textEq id "depth-after-zero") (bytesEq s b"0")) (some "db8e9f9fd73139be7052c9b59f291f407a073738d1f4cc0de4f32da1c6033a15") (boolIf (boolOr (boolAnd (textEq id "depth-after-empty") (bytesEq s b"")) (boolAnd (textEq id "depth-after-one") (bytesEq s b"1"))) (some "6fd91d470afb17851774f21343d7e157e095ba957a96650ff593fd85a22c21ed") none))

def depthBytes : Bytes -> Text := fun (b : Bytes) => hexEncode (sha256ToBytes (sha256 b))

def observedDepth : HookFixture -> ProcResult -> Bool := fun (row : HookFixture) (r : ProcResult) => (fun (x : HookInput) (want : FullReply) => option false (fun (pin : Text) => boolAnd (boolAnd (textEq (second (first row)) "hook-silent") (boolAnd (natEqB (exitCodeNat (first want)) 0) (bytesEq (second want) b""))) (boolAnd (textEq (depthBytes (first (second x))) "d44998fe31a58b2389ade785ca6a3fdd8677b4274013f020e7717c50cec43ef9") (fold (fun (rc : Nat) (out err : Bytes) => boolAnd (natEqB rc 0) (boolAnd (bytesEq err b"") (textEq (depthBytes out) pin))) (fun (_ : Nat) (_ _ : Bytes) => false) (fun (_ : FsErr) => false) (fun (_ _ : Bytes) => false) false r))) (depthWitness (first (first row)) (first x))) (second row) (second (second (second row)))

def hookChild : Bool -> HookFixture -> ProcResult -> Option Text := fun (old : Bool) (row : HookFixture) (r : ProcResult) => bind (suiteChild old (second (first row)) (second (second (second row))) r) (fun (why : Text) => boolIf (boolAnd old (textEq why "stdout")) (fun (_ : Unit) => boolIf (observedDepth row r) none (some why)) (fun (_ : Unit) => some why) unit)

-- Only three live reference rows can have a second result. Check
-- the switch as well as the row name. The saved result stays fixed.
def lawDepthWitness : Path (List (Option Text)) ((fun (f : Text -> Option Bytes -> Option Text) => ([f "depth-after-empty" (some b""), f "depth-after-one" (some b"1"), f "depth-after-zero" (some b"0"), f "depth-after-zero" (some b"1"), f "depth-after-empty" none, f "depth-after-one" (some b""), f "depth-at-zero" (some b"0")])) depthWitness) [some "6fd91d470afb17851774f21343d7e157e095ba957a96650ff593fd85a22c21ed", some "6fd91d470afb17851774f21343d7e157e095ba957a96650ff593fd85a22c21ed", some "db8e9f9fd73139be7052c9b59f291f407a073738d1f4cc0de4f32da1c6033a15", none, none, none, none] := refl

def lawDepthProcess : Path (List (Option Text)) ((fun (row : HookFixture) => ([hookChild false row (procExited 0 b"" b""), hookChild true row (procExited 0 b"" b""), hookChild false row (procExited 0 b"junk" b""), hookChild true row (procExited 0 b"junk" b""), hookChild true row (procExited 0 b"" b"x"), hookChild true row (procExited 1 b"" b""), hookChild true row procOver])) (pair (pair "depth-after-empty" "hook-silent") (pair (some b"") (pair b"wrong input" (pair (exitCodeOf 0) b""))))) [none, none, some "stdout", some "stdout", some "stderr", some "exit", some "output limit"] := refl

def suiteRun : HookFixture -> Bool -> List Bytes -> Script (Option Text) := fun (row : HookFixture) (old : Bool) (cmd : List Bytes) => (fun (x : HookInput) => option (scriptPure (Option Text) (some "launch")) (fun (sp : CmdSpec) => scriptBind ProcResult (Option Text) (procRun sp (first (second x))) (fun (r : ProcResult) => scriptPure (Option Text) (hookChild old row r))) (cmdSpec (suiteArgv (first x) cmd) tenSec 65536 16384)) (second row)

def suiteReference : HookFixture -> Option Bytes -> Script (Option Text) := fun (row : HookFixture) (py : Option Bytes) => option (scriptPure (Option Text) none) (fun (p : Bytes) => suiteRun row true [p, b"-I", b"-B", b"ports/prefer-rg-sd/old/prefer-rg-sd.py"]) py

def suiteReport : HookCounts -> Text -> Text -> Option Text -> Script HookStep -> Script HookStep := fun (st : HookCounts) (id src : Text) (problem : Option Text) (ok : Script HookStep) => option ok (fun (why : Text) => reportFail st id "{src} {why} mismatch") problem

def suiteObservation : HookFixture -> Option Text := fun (row : HookFixture) => (fun (x : HookInput) => suiteVerdict (second (first row)) (second (second x)) (fullResponse (first x) (first (second x)))) (second row)

def suiteProcesses : HookCounts -> HookFixture -> Bytes -> Option Bytes -> Script HookStep := fun (st : HookCounts) (row : HookFixture) (exe : Bytes) (py : Option Bytes) => (fun (id : Text) => scriptBind (Option Text) HookStep (suiteRun row false [exe]) (fun (actual : Option Text) => scriptBind (Option Text) HookStep (suiteReference row py) (fun (reference : Option Text) => suiteReport st id "reference" reference (suiteReport st id "hook" (suiteObservation row) (suiteReport st id "executable" actual (reportOk st id)))))) (first (first row))

def suiteHandle : HookCounts -> HookFixture -> List Bytes -> Script HookStep := fun (st : HookCounts) (row : HookFixture) (args : List Bytes) => boolIf (intLe (natToInt (listLen args)) 2) (option (reportFail st "?" "missing hook executable") (fun (exe : Bytes) => suiteProcesses st row exe (listGet args 1)) (listGet args 0)) (reportFail st "?" "extra arguments")

def suiteLine : HookCounts -> Bytes -> Script HookStep := fun (st : HookCounts) (line : Bytes) => option (reportFail st "?" "invalid full fixture") (fun (row : HookFixture) => scriptBind (List Bytes) HookStep argv (suiteHandle st row)) (bind (bytesToText line) suiteRow)

def fullTestStep : HookCounts -> StdinFrame -> Script HookStep := fun (st : HookCounts) (f : StdinFrame) => fold (suiteLine st) (reportFail st "?" "case line over frame cap") f

def testFull : Serve := serveOf 2097152 64 (frameLines 262144) 16384 (pack HookCounts (pair (pair 0 0) (pair fullTestStep expectFinish))) onInt
-- Check exit and bytes together. A gap in the full reader or an
-- unresolved rewrite cannot count as a silent result.
def lawSuiteVerdict : Path (List (Option Text)) ((fun (want : FullReply) => map (suiteVerdict "hook-silent" want) ((fun (cases : List WireReply) => cases) [inr (inr want), inr (inr (fullSilent (exitCodeOf 1))), inr (inr (pair (exitCodeOf 0) b"x")), inr (inl "analysis"), inl (inr "reader")])) (fullSilent (exitCodeOf 0))) [none, some "exit", some "stdout", some "analysis", some "reader"] := refl

-- Check both repeat limits and reject an array without a closing part.
-- Each copy of "ab" adds two bytes to the input.
def lawSavedDepth : Path (List (Option Nat)) (map (fun (s : Text) => map bytesLen (fullData s)) ["\{\"n\":262144,\"open\":\"[\",\"core\":\"0\",\"close\":\"]\"}", "\{\"n\":262145,\"open\":\"[\",\"core\":\"0\",\"close\":\"]\"}", "\{\"n\":1,\"open\":\"[\",\"core\":\"0\"}", "\{\"n\":65535,\"open\":\"ab\"}", "\{\"n\":65536,\"open\":\"ab\"}", "\{\"n\":65537,\"open\":\"ab\"}"]) [some 524289, none, none, some 131070, some 131072, none] := refl

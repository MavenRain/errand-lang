-- Identify the first failing assertion. All data are synthetic.
def failAt : Text -> Script ExitCode := fun (s : Text) => tell (pair (exitCodeOf 1) (textToBytes "FAIL {s}\n"))

def reversedSafely : Outcome -> Bool := fun (r : Outcome) => boolAnd (boolNot (first r)) (second r)

def partialTransfer : FsPath -> FsPath -> FsPath -> Plan := fun (src saved other : FsPath) => cons (inr (pair src (pair saved (sha256 b"previous")))) (listAppend (delta src none (some (inr saved))) (delta other none (asFile b"new")))

def requireTest : Text -> Script Bool -> Script ExitCode -> Script ExitCode := fun (id : Text) (test : Script Bool) (next : Script ExitCode) => scriptBind Bool ExitCode test (fun (ok : Bool) => boolIf ok next (failAt id))

def restored : FsPath -> FsPath -> FsPath -> FsPath -> Script ExitCode := fun (src saved other lock : FsPath) => requireTest "restored" (equalAt src (asFile b"previous")) (requireTest "backup gone" (equalAt saved none) (requireTest "user kept" (equalAt other (asFile b"user")) (requireTest "lock gone" (equalAt lock none) (tell (pair (exitCodeOf 0) b"installer rollback passed\n")))))

def expectUndo : FsPath -> FsPath -> FsPath -> FsPath -> Script ExitCode := fun (src saved other lock : FsPath) => scriptBind Outcome ExitCode (withLock lock (partialTransfer src saved other)) (fun (outcome : Outcome) => boolIf (reversedSafely outcome) (restored src saved other lock) (failAt "outcome {flag (first outcome)} {flag (second outcome)}"))

def verifyMoved : Edit -> Script ExitCode -> Script ExitCode := fun (e : Edit) (next : Script ExitCode) => either (fun (_ : Change) => failAt "type") (fun (m : Transfer) => requireTest "source gone" (equalAt (first m) none) (requireTest "backup bytes" (equalAt (first (second m)) (asFile b"previous")) (requireTest "visible" (visible e) next))) e

def provePrefix : Edit -> Edit -> Script ExitCode -> Script ExitCode := fun (a b : Edit) (next : Script ExitCode) => requireTest "move" (applyEdit a) (verifyMoved a (requireTest "link" (applyEdit b) (requireTest "linked" (visible b) (requireTest "undo link" (rollback (inverse b)) (requireTest "undo move" (rollback (inverse a)) next)))))

def testPartial : FsPath -> FsPath -> FsPath -> FsPath -> Script ExitCode := fun (src saved other lock : FsPath) => requireTest "write" (fsOk (fsWrite src b"previous")) (requireTest "user" (fsOk (fsWrite other b"user")) (provePrefix (inr (pair src (pair saved (sha256 b"previous")))) (inl (pair src (pair none (some (inr saved))))) (expectUndo src saved other lock)))

def testUndo : FsPath -> Script ExitCode := fun (home : FsPath) => option (failAt "path") (fun (src : FsPath) => option (failAt "backup path") (fun (saved : FsPath) => option (failAt "user path") (fun (other : FsPath) => option (failAt "lock path") (testPartial src saved other) (pathIn home "lock")) (pathIn home "user")) (pathIn home "backup")) (pathIn home "compiler")

def rollbackTest : Entry := entryOf 16777216 0 (scriptBind (Result FsErr FsPath) ExitCode fsTempdir (fun (r : Result FsErr FsPath) => resultCase FsErr FsPath (Script ExitCode) (fun (_ : FsErr) => failAt "tempdir") testUndo r)) interrupted

def lawFailureResult : Path (List Bool) (map reversedSafely [pair true true, pair false true, pair false false, pair true false]) [false, true, false, false] := refl

def lawFirstMove : Path (FsPath -> FsPath -> FsPath -> Plan) (fun (src saved other : FsPath) => partialTransfer src saved other) (fun (src saved other : FsPath) => cons (inr (pair src (pair saved (sha256 b"previous")))) (cons (inl (pair src (pair none (some (inr saved))))) (cons (inl (pair other (pair none (some (inl b"new"))))) nil))) := refl

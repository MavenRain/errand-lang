/* End-to-end file imports. Each invocation gets a private directory and DB. */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static int checks, failed;

static void fatal(const char *what) {
  perror(what);
  exit(2);
}

static void write_file(const char *path, const char *text) {
  FILE *out = fopen(path, "wb");
  if (out == NULL || fputs(text, out) < 0 || fclose(out) != 0) fatal(path);
}

/* Capture both streams to check exit status and the specific diagnostic. */
static void expect(int line, int code, const char *part, char *const argv[]) {
  char buf[4096];
  FILE *out = tmpfile();
  int status;
  if (out == NULL) fatal("tmpfile");
  pid_t child = fork();
  if (child < 0) fatal("fork");
  if (child == 0) {
    if (dup2(fileno(out), STDOUT_FILENO) < 0 || dup2(fileno(out), STDERR_FILENO) < 0) _exit(127);
    execv(argv[0], argv);
    _exit(127);
  }
  while (waitpid(child, &status, 0) < 0)
    if (errno != EINTR) fatal("waitpid");
  rewind(out);
  size_t len = fread(buf, 1, sizeof buf - 1u, out);
  buf[len] = '\0';
  if (ferror(out) || !feof(out) || fclose(out) != 0) fatal("read output");
  checks++;
  if (!WIFEXITED(status) || WEXITSTATUS(status) != code || strstr(buf, part) == NULL) {
    fprintf(stderr, "FAIL imports line %d, expected exit %d and '%s', status %d, got %s\n",
            line, code, part, status, buf);
    failed++;
  }
}

#define CLI(code, part, ...) expect(__LINE__, code, part, (char *[]){"build/langc", __VA_ARGS__, NULL})
#define EXAMPLE "examples/imports/main.lang"
#define OUTPUT "Sum of squares = 14\n"

static void check_at(int line, char *path, const char *source, int code, const char *part) {
  write_file(path, source);
  expect(line, code, part, (char *[]){"build/langc", "check", "--json", path, NULL});
}

#define check_source(...) check_at(__LINE__, __VA_ARGS__)

static void limits(const char *dir, char *root, char *library) {
  const char *source = "import \"b.lang\"\n";
  size_t bytes = 1048576u - strlen(source);
  char *padding = malloc(bytes + 2u);
  if (padding == NULL) fatal("malloc");
  memset(padding, ' ', bytes + 1u);
  padding[bytes] = '\0';
  write_file(library, padding);
  check_source(root, source, 0, "\"ok\":true");
  padding[bytes] = ' ';
  padding[bytes + 1u] = '\0';
  write_file(library, padding);
  check_source(root, source, 2, "IO_SIZE");
  free(padding);

  char path[128], text[128];
  for (unsigned i = 1; i <= 63u; i++) {
    snprintf(path, sizeof path, "%s/%u.lang", dir, i);
    snprintf(text, sizeof text, "import \"%u.lang\"\n", i + 1u);
    write_file(path, i == 63u ? "def last : Int := 63\ndef value : Int := last\n" : text);
  }
  check_source(root, "import \"1.lang\"\n", 0, "\"typed\":2");
  write_file(path, "import \"64.lang\"\n");
  snprintf(path, sizeof path, "%s/64.lang", dir);
  write_file(path, "");
  check_source(root, "import \"1.lang\"\n", 1, "IMPORT_LIMIT");
  for (unsigned i = 1; i <= 64u; i++) {
    snprintf(path, sizeof path, "%s/%u.lang", dir, i);
    unlink(path);
  }
}

/* Orbit and the DAO prelude inherit the scopes of their defining slots.
   The two libraries deliberately use different Member and Choice types. */
static void slots(char *root, char *a, char *b, char *db, char *dir) {
  write_file(a, "def Member : Type 0 := Unit\ndef Choice : Type 0 := Int\ndef Group : Type 0 := Unit\n"
                "def act : Group -> (Member -> Choice) -> Member -> Choice := fun (_ : Group) (f : Member -> Choice) => f\n"
                "def answer : Int := act unit (fun (_ : Member) => 42) unit\n");
  check_source(root, "import \"a.lang\" (answer)\ndef lawScope : Path Int answer 42 := refl\n", 0, "\"ok\":true");
  check_source(root, "import \"a.lang\" (answer)\ndef leaked : Type 0 := Orbit\n", 1, "unknown name Orbit");
  write_file(b, "def Member : Type 0 := Int\ndef Choice : Type 0 := Text\ndef Group : Type 0 := Unit\n"
                "def act : Group -> (Member -> Choice) -> Member -> Choice := fun (_ : Group) (f : Member -> Choice) => f\n"
                "def otherVote : Orbit := orbitProj (fun (_ : Member) => \"ok\")\n"
                "def message : Text := act unit (fun (_ : Member) => \"ok\") 5\n");
  check_source(root, "import \"a.lang\" (answer)\nimport \"b.lang\" (message)\n"
                     "def lawLibraries : Path (Prod Int Text) (pair answer message) (pair 42 \"ok\") := refl\n", 0, "\"ok\":true");
  write_file(b, "def Outcome : Type 0 := Trunc0 Unit\n"
                "def outcomeSet : isSet Outcome := fun (x : Outcome) (y : Outcome) (p : Path Outcome x y) (q : Path Outcome x y)"
                " => fun (i : I) => fun (j : I) => squash0 Unit x y p q i j\n");
  check_source(root, "import \"a.lang\" (act, answer)\nimport \"b.lang\" (outcomeSet)\n"
                     "def lawConfig : Path (Prod (Type 0) Int) (pair Config answer) (pair (Unit -> Int) 42) := refl\n",
               0, "\"ok\":true");
  CLI(0, "\"names\":4", "--db", db, "add", root);
  CLI(1, "no name", "--db", db, "query", "name", "Member");
  CLI(1, "no name", "--db", db, "query", "name", "Outcome");
  CLI(0, "\"names\":17", "--db", db, "export", dir);
  check_source(root, "import \"program.lang\" (act, answer, outcomeSet)\n"
                     "def lawRoundTrip : Path (Prod (Type 0) Int) (pair Config answer) (pair (Unit -> Int) 42) := refl\n",
               0, "\"ok\":true");
}

int main(void) {
  char dir[] = "build/imports.XXXXXX";
  char root[128], a[128], b[128], db[128], program[128], exe[128], alias[128];
  if (mkdtemp(dir) == NULL) fatal("mkdtemp");
  snprintf(root, sizeof root, "%s/root.lang", dir);
  snprintf(a, sizeof a, "%s/a.lang", dir);
  snprintf(b, sizeof b, "%s/b.lang", dir);
  snprintf(db, sizeof db, "%s/test.db", dir);
  snprintf(program, sizeof program, "%s/program.lang", dir);
  snprintf(exe, sizeof exe, "%s/example", dir);
  snprintf(alias, sizeof alias, "%s/alias.lang", dir);

  CLI(0, "\"parsed\":4,\"typed\":4", "check", "--json", "test/import/whole.lang");
  CLI(0, "\"parsed\":5,\"typed\":5", "check", "--json", "test/import/selected.lang");
  CLI(0, "\"parsed\":8,\"typed\":8", "check", "--json", "test/import/nested.lang");
  CLI(1, "NAME_UNKNOWN", "check", "--json", "test/import/hidden.lang");
  CLI(1, "PATH_END", "check", "--json", "test/import/false.lang");
  CLI(0, "b\"local/\"", "eval", "test/import/selected.lang", "configDir");
  CLI(1, "EVAL_ENTRY", "eval", "test/import/reuse.lang", "configDir");
  CLI(1, "EVAL_ENTRY", "--engine", "native", "eval", "test/import/reuse.lang", "configDir");
  CLI(0, OUTPUT, "run", EXAMPLE, "main");
  CLI(0, OUTPUT, "--engine", "eval", "run", EXAMPLE, "main");
  CLI(0, "", "build", EXAMPLE, "main", "-o", exe);
  expect(__LINE__, 0, OUTPUT, (char *[]){exe, NULL});

  check_source(root, "import \"../../examples/skill/g1.lang\" (sumSquares)\n", 0, "\"entries\":[]");
  CLI(126, "RUN_ENTRY", "run", root, "main");
  CLI(126, "RUN_ENTRY", "--engine", "eval", "run", root, "main");
  check_source(root, "import \"../../examples/skill/g1.lang\" (main)\n", 0, "\"name\":\"main\"");
  CLI(0, "385\n", "run", root, "main");
  check_source(root, "-- import \"missing\"\ndef import : Text := \"import\"\ndef copy : Text := import\n", 0, "\"typed\":2");
  check_source(root, "import \"\"\n", 1, "IMPORT_PATH");
  check_source(root, "import \"a\\u{0}.lang\"\n", 1, "IMPORT_PATH");
  check_source(root, "import \"{name}.lang\"\n", 1, "PARSE_EXPECT");
  check_source(root, "import \"a.lang\" ()\n", 1, "PARSE_EXPECT");
  check_source(root, "import \"a.lang\" (x,)\n", 1, "PARSE_EXPECT");
  check_source(root, "import \"missing.lang\"\n", 2, "\"code\":\"IO\"");
  CLI(0, "", "fmt", "--check", root);
  check_source(root, "import \"./root.lang\"\n", 1, "IMPORT_CYCLE");
  write_file(a, "import \"b.lang\"\n");
  write_file(b, "import \"./a.lang\"\n");
  check_source(root, "import \"a.lang\"\n", 1, "IMPORT_CYCLE");
  write_file(a, "def x : Int := 1\n");
  write_file(b, "def x : Int := 2\n");
  check_source(root, "import \"a.lang\" (noSuch)\n", 1, "IMPORT_NAME");
  check_source(root, "import \"a.lang\"\nimport \"b.lang\"\n", 1, "REFUSE_NAME");
  check_source(root, "import \"a.lang\"\ndef x : Int := 2\n", 1, "REFUSE_NAME");
  if (symlink("a.lang", alias) != 0) fatal("symlink");
  check_source(root, "import \"a.lang\" (x)\nimport \"alias.lang\"\n", 0, "\"typed\":1");
  write_file(b, "def y : Int := x\n");
  check_source(root, "import \"a.lang\"\nimport \"b.lang\"\n", 1, "NAME_UNKNOWN");
  write_file(b, "import \"a.lang\"\ndef y : Int := x\n");
  check_source(root, "import \"b.lang\" (x)\n", 1, "IMPORT_NAME");
  check_source(root, "import \"b.lang\"\ndef z : Int := x\n", 1, "NAME_UNKNOWN");
  write_file(b, "def bad : Int := \"text\"\n");
  check_source(root, "import \"b.lang\"\n", 1, "b.lang:1:1:");
  write_file(b, "def selected : Int := 42\ndef bad : Int := \"text\"\n");
  check_source(root, "import \"b.lang\" (selected)\n", 1, "b.lang:2:1:");
  write_file(b, "def rec bad : Int := 1\n");
  check_source(root, "import \"b.lang\"\n", 1, "REFUSE_REC");
  limits(dir, root, b);

  /* A repoint must reach both direct users and users behind a private def. */
  write_file(a, "def n : Int := 1\ndef helper : Int := 41\ndef direct : Int := intAdd helper n\n"
                "def delta : Int := intAdd n helper\ndef total : Int := intAdd delta 1\ndef spare : Int := 0\n");
  write_file(root, "import \"a.lang\" (total, direct, n)\n");
  CLI(0, "\"names\":3", "--db", db, "add", root);
  CLI(1, "no name", "--db", db, "query", "name", "helper");
  CLI(1, "no name", "--db", db, "query", "name", "delta");
  CLI(1, "no name", "--db", db, "query", "name", "spare");
  write_file(a, "def n : Int := 2\n");
  write_file(root, "import \"a.lang\"\n");
  CLI(0, "\"repointed\":3", "--db", db, "add", root);
  CLI(1, "no name", "--db", db, "query", "name", "dbHash0");
  CLI(0, "\"names\":3", "--db", db, "export", dir);
  CLI(0, "43\n", "eval", program, "direct");
  check_source(root, "import \"program.lang\" (n, total)\n\n"
                     "def lawRepoint : Path (Prod Int Int) (pair n total) (pair 2 44) := refl\n", 0, "\"ok\":true");
  CLI(0, "\"repointed\":0", "--db", db, "add", "test/import/selected.lang");
  CLI(0, "\"repointed\":0", "--db", db, "add", EXAMPLE);
  CLI(0, OUTPUT, "--db", db, "run", "main");
  CLI(0, "\"names\":13", "--db", db, "export", dir);
  CLI(0, "\"ok\":true", "check", "--json", program);
  CLI(0, OUTPUT, "run", program, "main");
  slots(root, a, b, db, dir);

  unlink(root);
  unlink(a);
  unlink(b);
  unlink(alias);
  unlink(program);
  unlink(exe);
  unlink(db);
  if (rmdir(dir) != 0) fatal("rmdir");
  printf("imports: %d/%d passed\n", checks - failed, checks);
  return failed != 0;
}

/* Offline checks for discovery files. Validate the published schema
   versions separately when a file changes. See docs/SERVICE.md. */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "mcp.h"
#include "service_test.h"

#define PROJECT "https://github.com/MavenRain/errand-lang"
#define RAW "https://raw.githubusercontent.com/MavenRain/errand-lang/main/"

static char text[65537];

static size_t read_doc(const char *path) {
  FILE *in = fopen(path, "rb");
  size_t n;
  if (!in) service_fail(__FILE__, __LINE__, path);
  n = fread(text, 1, sizeof text, in);
  REQUIRE(n && n < sizeof text && feof(in) && !ferror(in));
  REQUIRE(fclose(in) == 0 && !memchr(text, 0, n));
  text[n] = 0;
  return n;
}

static Item *document(const char *path) {
  size_t n = read_doc(path);
  return parse_json(text, n);
}

static void funding(void) {
  struct stat st;
  Item *root = document("funding.json");
  Item *fund = field(root, "funding");
  Item *channels = field(fund, "channels");
  Item *plans = field(fund, "plans");
  Item *plan = element(plans, 0);
  size_t i;
  REQUIRE(lstat(".github/FUNDING.yml", &st) < 0 && errno == ENOENT);
  REQUIRE(lstat("FUNDING.yml", &st) < 0 && errno == ENOENT);
  REQUIRE(equal(root, "$schema", 's', "https://fundingjson.org/schema/v1.1.0.json"));
  REQUIRE(equal(field(root, "entity"), "email", 's', "contact@example.invalid"));
  REQUIRE(equal(field(element(field(root, "projects"), 0), "repositoryUrl"), "url", 's', PROJECT));
  REQUIRE(plans->count == 1 && equal(plan, "status", 's', "inactive"));
  REQUIRE(channels->count == 2 && field(plan, "channels")->count == 2);
  for (i = 0; i < 2; ++i) {
    Item *id = element(field(plan, "channels"), i);
    REQUIRE(id->kind == 's' && !strcmp(id->value, i ? "open-collective" : "github-sponsors"));
    REQUIRE(equal(element(channels, i), "guid", 's', id->value));
    REQUIRE(equal(element(channels, i), "address", 's',
                  i ? "https://example.invalid/open-collective" : "https://example.invalid/github-sponsors"));
  }
  root = document(".well-known/ai-donate.json");
  REQUIRE(equal(root, "version", 's', "errand-ai-donate-v1"));
  REQUIRE(equal(root, "project", 's', PROJECT));
  REQUIRE(equal(root, "welcome", 'b', "true") && equal(root, "paymentEnabled", 'b', "false"));
  REQUIRE(equal(root, "requiresOperatorApproval", 'b', "true"));
  REQUIRE(field(root, "methods")->kind == 'a' && field(root, "methods")->count == 0);
  REQUIRE(equal(root, "funding", 's', RAW "funding.json"));
}

static void registry(void) {
  Item *root = document("server.json");
  Item *meta = field(field(root, "_meta"), "io.modelcontextprotocol.registry/publisher-provided");
  Item *local = field(meta, "local");
  Item *v, *arg;
  REQUIRE(equal(root, "$schema", 's',
    "https://static.modelcontextprotocol.io/schemas/2025-12-11/server.schema.json"));
  REQUIRE(equal(root, "name", 's', "io.github.MavenRain/errand-lang"));
  REQUIRE(equal(root, "version", 's', MCP_SERVER_VERSION));
  REQUIRE(equal(field(root, "repository"), "url", 's', PROJECT));
  REQUIRE(equal(meta, "status", 's', "draft"));
  REQUIRE(equal(local, "transport", 's', "stdio") && equal(local, "command", 's', "langc"));
  arg = element(field(local, "args"), 0);
  REQUIRE(field(local, "args")->count == 1 && arg->kind == 's' && !strcmp(arg->value, "mcp"));
  for (v = root->head; v; v = v->next)
    REQUIRE(strcmp(v->key, "remotes") && strcmp(v->key, "packages"));
}

void check_discovery(const Offer offers[3]) {
  Item *root = document("docs/openapi.yaml");
  Item *paths = field(root, "paths");
  Item *responses = field(field(root, "components"), "responses");
  Item *pay = field(responses, "PaymentRequired");
  Item *header = field(field(pay, "headers"), "PAYMENT-REQUIRED");
  Item *json = field(field(pay, "content"), "application/json");
  Item *props = field(field(json, "schema"), "properties");
  int i;
  REQUIRE(equal(root, "openapi", 's', "3.1.0") && paths->count == 3);
  REQUIRE(equal(header, "required", 'b', "true"));
  REQUIRE(equal(field(header, "schema"), "contentEncoding", 's', "base64"));
  REQUIRE(equal(field(props, "priceUSD"), "type", 's', "string"));
  REQUIRE(equal(field(props, "priceUSD"), "const", 's', "0.02"));
  REQUIRE(equal(field(props, "paymentEnabled"), "const", 'b', "false"));
  REQUIRE(equal(field(props, "error"), "const", 's', "Payments disabled"));
  for (i = 0; i < 3; ++i) {
    Item *op = field(field(paths, offers[i].path), "post");
    Item *codes = field(op, "responses");
    char price[16];
    snprintf(price, sizeof price, "0.%02u", offers[i].cents);
    REQUIRE(equal(op, "x-price-usd", 's', price));
    REQUIRE(equal(field(codes, "402"), "$ref", 's', "#/components/responses/PaymentRequired"));
    REQUIRE(field(codes, "200")->kind == 'o' && field(codes, "413")->kind == 'o');
  }
  funding();
  registry();
  read_doc("llms.txt");
  REQUIRE(!strncmp(text, "# errand-lang\n", strlen("# errand-lang\n")));
  REQUIRE(strstr(text, "Each x402 call costs USD 0.02. Local preview is free. Payments are disabled."));
  REQUIRE(strstr(text, RAW "funding.json") && strstr(text, RAW ".well-known/ai-donate.json"));
  REQUIRE(strstr(text, RAW "docs/openapi.yaml") && strstr(text, RAW "server.json"));
}

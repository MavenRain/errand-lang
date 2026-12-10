/* errand-lang S7 U7: the tool glue of `langc [--db PATH] mcp` (docs/MCP.md
   sections 5 to 7). The protocol layer is src/mcp_proto.h. */
#ifndef LANG_MCP_H
#define LANG_MCP_H

#include <stdio.h>
#include "front/check.h"

/* The version string in serverInfo.version of the initialize result. */
#define MCP_SERVER_VERSION "0.7.0"

/* The source name of the check tool in a parse diagnostic. */
#define MCP_CHECK_SOURCE "source.lang"

/* Prints one `entry ...` line and one `serve ...` line for each program
   definition of M that is an Entry or a Serve, in source order, then `ok`,
   on OUT. `langc check` and the check tool both use it. */
void check_summary_print(const Machine *m, FILE *out);

/* Runs the MCP stdio server on IN and OUT. Each query tool opens DB_PATH
   (errand.db when DB_PATH is NULL) read-only for one step. Returns 0 on EOF,
   or 2 on a write or flush error on OUT. */
int mcp_run(const char *db_path, FILE *in, FILE *out);

#endif

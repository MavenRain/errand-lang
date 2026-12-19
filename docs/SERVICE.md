# Local HTTP tools and funding

Each x402 call costs USD 0.02. **Do not send funds.**
The payment addresses are placeholders. The CLI has no payment adapter.

Use a guest `Serve` definition for stdin frames. Use [langc mcp](MCP.md)
for the 11 stdio tools. These interfaces do not use HTTP.

## Start the service

Build the compiler as shown in the [README](../README.md). Run the
server on a trusted computer. Other local processes can reach this port.
In preview, they can read names and hashes from the database you select.

```text
build/langc [--db PATH] serve [--port N] [--once] [--preview]
```

The server binds to IPv4 loopback and prints the URL on stdout. The
default port is 0. The operating system selects a free port in that
case. To use a fixed port, give a decimal number from 1 to 65535.
Use `--once` to close the listener after one connection. Otherwise,
stop the process when you finish. An invalid option or a listener error
gives exit code 2. The server writes no request log.

To check the price, start a listener in one terminal.

```sh
build/langc serve --port 8080 --once
```

In a second terminal, send one POST request.

```sh
curl -i -H 'Content-Type: text/plain' --data-binary 'def answer : Nat := 42' http://127.0.0.1:8080/v1/check
```

Expect HTTP 402, a `PAYMENT-REQUIRED` header and this JSON body.

```json
{"path":"/v1/check","priceUSD":"0.02","paymentEnabled":false,"error":"Payments disabled"}
```

To run the check locally, start the listener with
`build/langc serve --port 8080 --once --preview` and repeat the POST.
Expect HTTP 200. Read `ok` in the [check result](CHECK-JSON.md) to
see if the program passed. A type error also gives HTTP 200 with
`ok` set to `false`. The check ran and found an error.

## Requests

Inline checks require self-contained source. An import returns the
`IMPORT_SOURCE` diagnostic without opening a host file. Use
`langc check --json FILE` for programs with imports.

Send an HTTP/1.1 POST to an exact path in the table. Use the printed
host and port in `Host`. Send plain UTF-8 text without a NUL byte.
Do not wrap the text in JSON. Give the byte count in one
`Content-Length` field. An absent length means zero bytes.
The service does not run the submitted script or the generated port.

| Path | Body | Maximum bytes | USD per call | Atomic units |
|---|---|---:|---:|---:|
| `/v1/check` | Errand guest source | 1048576 | 0.02 | 20000 |
| `/v1/find-by-signature` | One type, for example `Nat -> Nat` | 1024 | 0.02 | 20000 |
| `/v1/port` | Literal Python or Bash output lines | 16384 | 0.02 | 20000 |

For lookup, run `build/langc --db PATH serve --preview`. The server opens
this database read-only for each lookup. The request cannot select a file.
The result has a `matches` array of name and hash pairs, in query order.
An empty array means that no definition matched. No implicit database
is available. Only preview accepts `--db PATH`.

### Supported ports

Use one language in a request. Put one statement on each line.
Separate lines with LF. The last LF is optional.

- For Python, an optional first line is `#!/usr/bin/env python3`.
  Use `print("text")` or `print('text')`.
- For Bash, an optional first line is `#!/bin/bash` or
  `#!/usr/bin/env bash`. Use `echo 'text'` or `printf '%s\n' 'text'`.
  The text for `echo` must not start with `-`.

Use UTF-8. Exclude ASCII control characters, backslashes and the
closing quote from the text. Empty text gives one blank output line.
The server refuses other syntax, including expressions, blank input
lines and mixed languages.
One unsupported line causes refusal of the entire port.

The server encodes the output as bytes in a fixed Errand `Entry`. It
formats and checks the generated program before it returns `source`
and `check`. See the [port laws](../service/port.lang).

## Prices and payments

The [OpenAPI 3.1 file](openapi.yaml) uses JSON syntax, which YAML 1.2
also accepts. Each operation gives a display price and an `x-errand`
object. The [policy](../service/policy.lang) checks the price in cents,
the atomic amount string and the body cap.

The [x402 v2 HTTP transport](https://github.com/x402-foundation/x402/blob/main/specs/transports-v2/http.md)
uses Base64 JSON in `PAYMENT-REQUIRED`. The challenge gives the local
resource URL, one `exact` offer and a 60 second payment limit. The example
network is `eip155:84532`. One unit is 0.000001 USDC. The challenge
specifies `"20000"` units for each tool. The `asset` and `payTo` values
are deliberately unusable. Local preview is free.

A valid request gets a quote by default. Only `--preview` lets a request
run a tool. Omit payment headers. Even in preview, `PAYMENT-SIGNATURE`
and the legacy `X-PAYMENT` cause a 402 response.

The [authorization laws](../service/payment.lang) and the C tests cover
the [x402 authorization flow](https://github.com/x402-foundation/x402/blob/main/specs/x402-specification-v2.md).
Only a local test fixture provides a facilitator. It verifies a synthetic
request, runs a test tool, simulates settlement and returns a
`PAYMENT-RESPONSE` receipt. If a tool fails or returns empty or oversized
output, the server skips settlement. A settlement failure withholds the
result. This tests the order and HTTP encoding.
It does not verify a wallet signature or settle a transaction.

Real payments require a confirmed network, asset and recipient, a trusted
adapter that validates the payload and the quoted resource and prevents
replay, and separate approval. No CLI option enables the test fixture.

## Limits and errors

The server handles one request per connection and one connection at a
time. The header limit is 8192 bytes, including the request line and final
blank line. Reads share a five second deadline. Writes get a separate
five second deadline. Each transfer loop also has a finite retry limit.
These limits apply to socket I/O. They do not time the checker.
The checker uses the same 1 GiB arena limit as MCP. The server caps a
tool reply at 1 MiB and discards incomplete output.

| HTTP status | Meaning |
|---:|---|
| 400 | Bad framing, invalid host, transfer coding or incomplete body |
| 402 | Price quote. Payments are disabled |
| 403 | An Origin header is present |
| 404 | Unknown path, including a query string or a trailing slash |
| 405 | The path requires POST |
| 408 | The read deadline or retry limit expired |
| 413 | The declared byte count exceeds the tool cap |
| 417 | An Expect header is present |
| 422 | Invalid text, an unsuccessful signature query or unsupported port |
| 431 | The header does not fit |
| 500 | Internal error or output limit |
| 503 | No database was selected or the database could not open |

## Discovery and support

- [llms.txt](../llms.txt) gives agents the project links in the
  [llms.txt format](https://llmstxt.org/).
- The project uses the account-wide `MavenRain/.github/FUNDING.yml`
  under [Q-S1-12](PLAN.md). Keep the GitHub default. Do not add a local
  override. The [funding manifest](../funding.json) has an inactive
  plan and placeholders for GitHub Sponsors and Open Collective.
- [ai-donate.json](../.well-known/ai-donate.json) uses the project format
  `errand-ai-donate-v1`. We welcome voluntary support from people and
  agents. Agents need operator approval. No payment method is active.
  The file is a repository document. No public endpoint is deployed.
- [server.json](../server.json) is a draft for the existing stdio MCP
  server. It gives the source, version and local command. Before
  publication, choose a [supported package or public MCP endpoint](https://modelcontextprotocol.io/registry/quickstart).
  Verify ownership and the release. Validate the completed entry.
  Get separate approval for distribution, deployment and publication.
  No package or MCP remote is advertised.

## Validation

Run `make check-service` from the repository root with loopback access.
It checks the three Errand files, compares the OpenAPI terms and
runs the CLI and sanitizer tests. This target is part of `make check`.
The offline tests do not fetch schemas or contact a payment service.

When the files change, also run the following schema checks with
`check-jsonschema` and access to the public schemas. These checks
do not submit the documents to the registries.

```sh
check-jsonschema --schemafile https://fundingjson.org/schema/v1.1.0.json funding.json
check-jsonschema --schemafile https://static.modelcontextprotocol.io/schemas/2025-12-11/server.schema.json server.json
check-jsonschema --schemafile https://spec.openapis.org/oas/3.1/schema-base/2025-11-23 docs/openapi.yaml
```

See the [funding format](https://fundingjson.org/), the
[MCP schema](https://static.modelcontextprotocol.io/schemas/2025-12-11/server.schema.json)
and the [OpenAPI schemas](https://spec.openapis.org/oas/).
Schema acceptance does not mean that a registry has accepted a listing.

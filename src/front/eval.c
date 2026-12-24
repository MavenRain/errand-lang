/* The evaluator, the conversion test, quote and the printer (see
   front/core.h). SHARED by the tcc kits. */
#include "front/core.h"
#include "front/eval_int.h"
#include "front/ops.h"
#include "front/crypto.h"
#include "front/json.h"
#include "front/pattern.h"
#include "front/script.h"

#include <string.h>

#define PRINT_DEPTH_MAX 200u
#define PRINT_NAMES_MAX PRINT_DEPTH_MAX
#define VARIES 0xffu

static const char *const OP_NAMES[] = {
  [OP_NAT] = "Nat", [OP_FLAG] = "Flag", [OP_UNIT] = "Unit", [OP_PROD] = "Prod",
  [OP_SUM] = "Sum", [OP_OPTION] = "Option", [OP_LIST] = "List",
  [OP_FAMILY] = "?", [OP_UNIT_VAL] = "unit", [OP_FLAG_YES] = "flagYes",
  [OP_FLAG_NO] = "flagNo", [OP_PAIR] = "pair", [OP_INL] = "inl", [OP_INR] = "inr",
  [OP_NONE] = "none", [OP_SOME] = "some", [OP_NIL] = "nil", [OP_CONS] = "cons",
  [OP_PACK] = "pack", [OP_CTOR] = "?", [OP_FIRST] = "first",
  [OP_SECOND] = "second", [OP_EITHER] = "either", [OP_OPTION_ELIM] = "option", [OP_ELIM] = "elim",
  [OP_PURE] = "pure", [OP_MAP] = "map", [OP_BIND] = "bind", [OP_FOLD_NAT] = "fold",
  [OP_FOLD_LIST] = "fold", [OP_FOLD_FAMILY] = "fold", [OP_UNFOLD] = "unfold",
  [OP_FILTER] = "filter", [OP_WITNESS] = "witness", [OP_PAYLOAD] = "payload",
  [OP_NAT_ADD] = "natAdd", [OP_NAT_SUB] = "natSub",
  [OP_NAT_EQ] = "natEq", [OP_NAT_LE] = "natLe",
  [OP_FLAG_IF] = "flagIf",
  [OP_NAT_DIV] = "natDiv", [OP_NAT_MOD] = "natMod", [OP_FM_LEN] = "len",
  [OP_PROJ] = "?", [OP_KMAP] = "Map", [OP_KMAP_OF] = "mapOf",
  [OP_KMAP_GET] = "mapGet", [OP_KMAP_SET] = "mapSet",
  [OP_INTERVAL] = "I", [OP_TRANSP] = "transp",
  [OP_TRANSP_BACK] = "transpBack",
  [OP_SYSTEM] = "system", [OP_HCOMP] = "hcomp", [OP_FIN] = "Fin",
  [OP_FIN_ADD] = "finAdd", [OP_FIN_NEG] = "finNeg", [OP_FIN_CASE] = "finCase",
  [OP_GLUE] = "Glue", [OP_GLUE_ELEM] = "glue", [OP_UNGLUE] = "unglue",
  [OP_NONZERO] = "NonZero", [OP_NONZERO_OF] = "nonZero", [OP_NONZERO_VALUE] = "nonZeroValue",
  [OP_ADD_FITS] = "AddFits", [OP_MUL_FITS] = "MulFits", [OP_FITS] = "fits",
  [OP_ADD_FITS_OF] = "addFits", [OP_MUL_FITS_OF] = "mulFits", [OP_NAT_MUL] = "natMul",
  [OP_BOOL] = "Bool", [OP_BOOL_TRUE] = "true", [OP_BOOL_FALSE] = "false",
  [OP_BOOL_AND] = "boolAnd", [OP_BOOL_OR] = "boolOr", [OP_BOOL_NOT] = "boolNot",
  [OP_BOOL_EQ] = "boolEq", [OP_BOOL_IF] = "boolIf",
  [OP_INT] = "Int", [OP_TEXT] = "Text", [OP_BYTES] = "Bytes",
  [OP_INT_ADD] = "intAdd", [OP_INT_SUB] = "intSub", [OP_INT_MUL] = "intMul",
  [OP_INT_NEG] = "intNeg", [OP_INT_EQ] = "intEq", [OP_INT_LT] = "intLt",
  [OP_INT_LE] = "intLe", [OP_INT_DIVMOD] = "intDivMod",
  [OP_NAT_TO_INT] = "natToInt", [OP_INT_TO_NAT] = "intToNat",
  [OP_LIST_LEN] = "listLen", [OP_LIST_APPEND] = "listAppend", [OP_LIST_GET] = "listGet",
  [OP_GMAP] = "Map", [OP_GMAP_OF] = "mapEmpty", [OP_MAP_INSERT] = "mapInsert",
  [OP_MAP_DELETE] = "mapDelete", [OP_MAP_LOOKUP] = "mapLookup", [OP_MAP_FOLD] = "mapFold",
  [OP_MAP_SIZE] = "mapSize",
  [OP_BYTES_LEN] = "bytesLen", [OP_BYTES_SLICE] = "bytesSlice", [OP_BYTES_CONCAT] = "bytesConcat",
  [OP_BYTES_EQ] = "bytesEq", [OP_BYTES_LT] = "bytesLt",
  [OP_TEXT_TO_BYTES] = "textToBytes", [OP_BYTES_TO_TEXT] = "bytesToText",
  [OP_BYTES_UTF8_ERROR] = "bytesUtf8Error",
  [OP_TEXT_LEN] = "textLen", [OP_TEXT_BYTE_LEN] = "textByteLen", [OP_TEXT_CONCAT] = "textConcat",
  [OP_TEXT_EQ] = "textEq", [OP_TEXT_LT] = "textLt", [OP_TEXT_SLICE] = "textSlice",
  [OP_TEXT_SPLIT] = "textSplit", [OP_TEXT_JOIN] = "textJoin", [OP_TEXT_TRIM] = "textTrim",
  [OP_TEXT_REPLACE] = "textReplace", [OP_TEXT_FIND] = "textFind",
  [OP_TEXT_STARTS_WITH] = "textStartsWith", [OP_TEXT_ENDS_WITH] = "textEndsWith",
  [OP_TEXT_LINES] = "textLines", [OP_TEXT_UPPER] = "textUpper", [OP_TEXT_LOWER] = "textLower",
  [OP_INT_TO_TEXT] = "intToText", [OP_TEXT_TO_INT] = "textToInt",
  [OP_PATTERN] = "Pattern",
  [OP_PAT_NOTHING] = "nothing", [OP_PAT_EMPTY] = "empty", [OP_PAT_LITERAL] = "literal",
  [OP_PAT_ANY_CHAR] = "anyChar", [OP_PAT_NOT_NEWLINE] = "notNewline",
  [OP_PAT_DIGIT] = "digit", [OP_PAT_LETTER] = "letter",
  [OP_PAT_WHITESPACE] = "whitespace", [OP_PAT_WORD_CHAR] = "wordChar",
  [OP_PAT_ONE_OF] = "oneOf", [OP_PAT_IN_RANGE] = "inRange",
  [OP_PAT_ANY_CHAR_EXCEPT] = "anyCharExcept",
  [OP_PAT_THEN] = "then", [OP_PAT_OR] = "or",
  [OP_PAT_ZERO_OR_MORE] = "zeroOrMore", [OP_PAT_ONE_OR_MORE] = "oneOrMore",
  [OP_PAT_OPTIONAL] = "optional", [OP_PAT_EXACTLY] = "exactly",
  [OP_PAT_AT_LEAST] = "atLeast", [OP_PAT_BETWEEN] = "between",
  [OP_PAT_ZERO_OR_MORE_FEWEST] = "zeroOrMoreFewest",
  [OP_PAT_ONE_OR_MORE_FEWEST] = "oneOrMoreFewest",
  [OP_PAT_OPTIONAL_FEWEST] = "optionalFewest",
  [OP_PAT_AT_LEAST_FEWEST] = "atLeastFewest",
  [OP_PAT_BETWEEN_FEWEST] = "betweenFewest",
  [OP_PAT_TEXT_START] = "textStart", [OP_PAT_TEXT_END] = "textEnd",
  [OP_PAT_LINE_START] = "lineStart", [OP_PAT_LINE_END] = "lineEnd",
  [OP_PAT_WORD_BOUNDARY] = "wordBoundary", [OP_PAT_NOT_WORD_BOUNDARY] = "notWordBoundary",
  [OP_PAT_AHEAD] = "ahead", [OP_PAT_NOT_AHEAD] = "notAhead",
  [OP_PAT_BEHIND] = "behind", [OP_PAT_NOT_BEHIND] = "notBehind",
  [OP_PAT_IGNORE_CASE] = "ignoreCase",
  [OP_PAT_THEN_SKIP] = "thenSkip", [OP_PAT_SKIP_THEN] = "skipThen",
  [OP_PAT_PURE] = "patPure", [OP_PAT_MAP] = "patMap",
  [OP_PAT_MATCHED] = "matched", [OP_PAT_SPAN] = "span",
  [OP_PAT_MATCH_WHOLE] = "patMatchWhole", [OP_PAT_MATCH_PREFIX] = "patMatchPrefix",
  [OP_PAT_FIND] = "patFind", [OP_PAT_CONTAINS] = "patContains",
  [OP_PAT_SCAN] = "patScan", [OP_PAT_FIND_ALL] = "patFindAll",
  [OP_PAT_REPLACE_ALL] = "patReplaceAll", [OP_PAT_REPLACE_FIRST] = "patReplaceFirst",
  [OP_PAT_SPLIT] = "patSplit", [OP_PAT_COUNT] = "patCount",
  [OP_FOUND] = "Found", [OP_FOUND_OF] = "found",
  [OP_FOUND_START] = "foundStart", [OP_FOUND_END] = "foundEnd", [OP_FOUND_VALUE] = "foundValue",
  [OP_PIECE] = "Piece", [OP_PIECE_GAP] = "pieceGap", [OP_PIECE_HIT] = "pieceHit",
  [OP_FOLD_PIECE] = "fold",
  [OP_SHA256_DIGEST] = "Sha256Digest", [OP_SHA256_OF] = "sha256Of",
  [OP_SHA256] = "sha256", [OP_SHA256_TO_BYTES] = "sha256ToBytes",
  [OP_HEX_ENCODE] = "hexEncode", [OP_HEX_DECODE] = "hexDecode",
  [OP_BASE64_ENCODE] = "base64Encode", [OP_BASE64_DECODE] = "base64Decode",
  [OP_JSON] = "Json", [OP_JSON_DEC_OF] = "jsonDecimalOf",
  [OP_JSON_NULL] = "jsonNull", [OP_JSON_BOOL] = "jsonBool",
  [OP_JSON_INT] = "jsonInt", [OP_JSON_DECIMAL] = "jsonDecimal",
  [OP_JSON_TEXT] = "jsonText", [OP_JSON_ARRAY] = "jsonArray",
  [OP_JSON_OBJECT] = "jsonObject",
  [OP_JSON_IS_NULL] = "jsonIsNull", [OP_JSON_AS_BOOL] = "jsonAsBool",
  [OP_JSON_AS_INT] = "jsonAsInt", [OP_JSON_AS_DECIMAL] = "jsonAsDecimal",
  [OP_JSON_AS_TEXT] = "jsonAsText", [OP_JSON_AS_ARRAY] = "jsonAsArray",
  [OP_JSON_AS_OBJECT] = "jsonAsObject",
  [OP_JSON_FIELD] = "jsonField", [OP_JSON_INDEX] = "jsonIndex",
  [OP_JSON_DECODE] = "jsonDecode", [OP_JSON_ERROR] = "jsonError",
  [OP_JSON_PRINT] = "jsonPrint",
  [OP_FS_PATH] = "FsPath", [OP_FS_PATH_OF] = "fsPathOf",
  [OP_FS_PATH_MAKE] = "fsPath", [OP_FS_PATH_BYTES] = "fsPathBytes",
  [OP_UTC_TIME] = "UtcTime", [OP_UTC_TIME_OF] = "utcTimeOf",
  [OP_UTC_TIME_MICROS] = "utcTimeMicros", [OP_UTC_TIME_OF_MICROS] = "utcTimeOfMicros",
  [OP_FORMAT_ISO8601] = "formatIso8601", [OP_ISO8601_PARSE] = "iso8601Parse",
  [OP_INSTANT] = "Instant", [OP_INSTANT_OF] = "instantOf",
  [OP_INSTANT_SINCE] = "instantSince",
  [OP_DURATION] = "Duration", [OP_DURATION_OF] = "durationOf",
  [OP_DURATION_OF_NANOS] = "durationOfNanos", [OP_DURATION_NANOS] = "durationNanos",
  [OP_EXIT_CODE] = "ExitCode", [OP_EXIT_CODE_OF] = "exitCodeOf",
  [OP_EXIT_CODE_CLAMP] = "exitCodeClamp", [OP_EXIT_CODE_NAT] = "exitCodeNat",
  [OP_SCRIPT_BIND] = "scriptBind",
  [OP_FS_PATH_JOIN] = "fsPathJoin", [OP_FS_PATH_PARENT] = "fsPathParent",
  [OP_FS_PATH_NAME] = "fsPathName", [OP_FS_PATH_EXT] = "fsPathExt",
  [OP_FS_GLOB_MATCH] = "fsGlobMatch",
  [OP_FS_STAT] = "FsStat", [OP_FS_STAT_OF] = "fsStatOf",
  [OP_FS_STAT_KIND_CODE] = "fsStatKindCode", [OP_FS_STAT_SIZE] = "fsStatSize",
  [OP_FS_STAT_MODIFIED] = "fsStatModified", [OP_FS_STAT_MODE] = "fsStatMode",
  [OP_CMD_SPEC] = "CmdSpec", [OP_CMD_SPEC_OF] = "cmdSpecOf",
  [OP_CMD_SPEC_MAKE] = "cmdSpec", [OP_CMD_WITH_CWD] = "cmdWithCwd",
  [OP_CMD_WITH_ENV] = "cmdWithEnv", [OP_CMD_CLEAR_ENV] = "cmdClearEnv",
  [OP_HTTP_REQ] = "HttpReq", [OP_HTTP_REQ_OF] = "httpReqOf",
  [OP_HTTP_REQ_MAKE] = "httpReq", [OP_HTTP_WITH_HEADER] = "httpWithHeader",
  [OP_HTTP_RESP] = "HttpResp", [OP_HTTP_RESP_OF] = "httpRespOf",
  [OP_HTTP_RESP_STATUS] = "httpRespStatus",
  [OP_HTTP_RESP_HEADER] = "httpRespHeader",
  [OP_HTTP_RESP_BODY] = "httpRespBody",
  [OP_TRUST_ANCHORS] = "TrustAnchors", [OP_TRUST_ANCHORS_OF] = "trustAnchorsOf",
  [OP_TRUST_PEM_PARSE] = "trustPemParse",
  [OP_TRUST_ANCHORS_COUNT] = "trustAnchorsCount",
  [OP_BYTES_DOT_I16] = "bytesDotI16"
};

/* The number of arguments of each operation. VARIES: it comes from the
   family tables. */
static const unsigned char OP_ARITY[] = {
  [OP_NAT] = 0, [OP_FLAG] = 0, [OP_UNIT] = 0, [OP_PROD] = 2, [OP_SUM] = 2,
  [OP_OPTION] = 1, [OP_LIST] = 1, [OP_FAMILY] = VARIES,
  [OP_UNIT_VAL] = 0, [OP_FLAG_YES] = 0, [OP_FLAG_NO] = 0, [OP_PAIR] = 2,
  [OP_INL] = 1, [OP_INR] = 1, [OP_NONE] = 0, [OP_SOME] = 1, [OP_NIL] = 0,
  [OP_CONS] = 2, [OP_PACK] = 2, [OP_CTOR] = VARIES, [OP_FIRST] = 1,
  [OP_SECOND] = 1, [OP_EITHER] = 3, [OP_OPTION_ELIM] = 3, [OP_ELIM] = VARIES, [OP_PURE] = 1,
  [OP_MAP] = 2, [OP_BIND] = 2, [OP_FOLD_NAT] = 3, [OP_FOLD_LIST] = 3,
  [OP_FOLD_FAMILY] = VARIES, [OP_UNFOLD] = 3, [OP_FILTER] = 2, [OP_WITNESS] = 1,
  [OP_PAYLOAD] = 1, [OP_NAT_ADD] = 3, [OP_NAT_SUB] = 2,
  [OP_NAT_EQ] = 2, [OP_NAT_LE] = 2, [OP_FLAG_IF] = 3,
  [OP_NAT_DIV] = 2, [OP_NAT_MOD] = 2, [OP_FM_LEN] = 2,
  [OP_PROJ] = 1, [OP_KMAP] = 2, [OP_KMAP_OF] = VARIES, [OP_KMAP_GET] = 3, [OP_KMAP_SET] = 4,
  [OP_INTERVAL] = 0, [OP_TRANSP] = 3,
  [OP_TRANSP_BACK] = 3,
  [OP_SYSTEM] = VARIES, [OP_HCOMP] = 4, [OP_FIN] = 1, [OP_FIN_ADD] = 3,
  [OP_FIN_NEG] = 2, [OP_FIN_CASE] = VARIES, [OP_GLUE] = 3, [OP_GLUE_ELEM] = 3,
  [OP_UNGLUE] = 4,
  [OP_NONZERO] = 1, [OP_NONZERO_OF] = 1, [OP_NONZERO_VALUE] = 1,
  [OP_ADD_FITS] = 2, [OP_MUL_FITS] = 2, [OP_FITS] = 0, [OP_ADD_FITS_OF] = 2,
  [OP_MUL_FITS_OF] = 2, [OP_NAT_MUL] = 3,
  [OP_BOOL] = 0, [OP_BOOL_TRUE] = 0, [OP_BOOL_FALSE] = 0,
  [OP_BOOL_AND] = 2, [OP_BOOL_OR] = 2, [OP_BOOL_NOT] = 1,
  [OP_BOOL_EQ] = 2, [OP_BOOL_IF] = 3,
  [OP_INT] = 0, [OP_TEXT] = 0, [OP_BYTES] = 0,
  [OP_INT_ADD] = 2, [OP_INT_SUB] = 2, [OP_INT_MUL] = 2,
  [OP_INT_NEG] = 1, [OP_INT_EQ] = 2, [OP_INT_LT] = 2,
  [OP_INT_LE] = 2, [OP_INT_DIVMOD] = 2,
  [OP_NAT_TO_INT] = 1, [OP_INT_TO_NAT] = 1,
  [OP_LIST_LEN] = 1, [OP_LIST_APPEND] = 2, [OP_LIST_GET] = 2,
  [OP_GMAP] = 2, [OP_GMAP_OF] = VARIES, [OP_MAP_INSERT] = 3,
  [OP_MAP_DELETE] = 2, [OP_MAP_LOOKUP] = 2, [OP_MAP_FOLD] = 3,
  [OP_MAP_SIZE] = 1,
  [OP_BYTES_LEN] = 1, [OP_BYTES_SLICE] = 3, [OP_BYTES_CONCAT] = 2,
  [OP_BYTES_EQ] = 2, [OP_BYTES_LT] = 2,
  [OP_TEXT_TO_BYTES] = 1, [OP_BYTES_TO_TEXT] = 1, [OP_BYTES_UTF8_ERROR] = 1,
  [OP_TEXT_LEN] = 1, [OP_TEXT_BYTE_LEN] = 1, [OP_TEXT_CONCAT] = 2,
  [OP_TEXT_EQ] = 2, [OP_TEXT_LT] = 2, [OP_TEXT_SLICE] = 3,
  [OP_TEXT_SPLIT] = 2, [OP_TEXT_JOIN] = 2, [OP_TEXT_TRIM] = 1,
  [OP_TEXT_REPLACE] = 3, [OP_TEXT_FIND] = 2,
  [OP_TEXT_STARTS_WITH] = 2, [OP_TEXT_ENDS_WITH] = 2,
  [OP_TEXT_LINES] = 1, [OP_TEXT_UPPER] = 1, [OP_TEXT_LOWER] = 1,
  [OP_INT_TO_TEXT] = 1, [OP_TEXT_TO_INT] = 1,
  [OP_PATTERN] = 1,
  [OP_PAT_NOTHING] = 0, [OP_PAT_EMPTY] = 0, [OP_PAT_LITERAL] = 1,
  [OP_PAT_ANY_CHAR] = 0, [OP_PAT_NOT_NEWLINE] = 0,
  [OP_PAT_DIGIT] = 0, [OP_PAT_LETTER] = 0,
  [OP_PAT_WHITESPACE] = 0, [OP_PAT_WORD_CHAR] = 0,
  [OP_PAT_ONE_OF] = 1, [OP_PAT_IN_RANGE] = 2,
  [OP_PAT_ANY_CHAR_EXCEPT] = 1,
  [OP_PAT_THEN] = 2, [OP_PAT_OR] = 2,
  [OP_PAT_ZERO_OR_MORE] = 1, [OP_PAT_ONE_OR_MORE] = 1,
  [OP_PAT_OPTIONAL] = 1, [OP_PAT_EXACTLY] = 2,
  [OP_PAT_AT_LEAST] = 2, [OP_PAT_BETWEEN] = 3,
  [OP_PAT_ZERO_OR_MORE_FEWEST] = 1, [OP_PAT_ONE_OR_MORE_FEWEST] = 1,
  [OP_PAT_OPTIONAL_FEWEST] = 1, [OP_PAT_AT_LEAST_FEWEST] = 2,
  [OP_PAT_BETWEEN_FEWEST] = 3,
  [OP_PAT_TEXT_START] = 0, [OP_PAT_TEXT_END] = 0,
  [OP_PAT_LINE_START] = 0, [OP_PAT_LINE_END] = 0,
  [OP_PAT_WORD_BOUNDARY] = 0, [OP_PAT_NOT_WORD_BOUNDARY] = 0,
  [OP_PAT_AHEAD] = 1, [OP_PAT_NOT_AHEAD] = 1,
  [OP_PAT_BEHIND] = 1, [OP_PAT_NOT_BEHIND] = 1,
  [OP_PAT_IGNORE_CASE] = 1,
  [OP_PAT_THEN_SKIP] = 2, [OP_PAT_SKIP_THEN] = 2,
  [OP_PAT_PURE] = 1, [OP_PAT_MAP] = 2,
  [OP_PAT_MATCHED] = 1, [OP_PAT_SPAN] = 1,
  [OP_PAT_MATCH_WHOLE] = 2, [OP_PAT_MATCH_PREFIX] = 2,
  [OP_PAT_FIND] = 2, [OP_PAT_CONTAINS] = 2,
  [OP_PAT_SCAN] = 2, [OP_PAT_FIND_ALL] = 2,
  [OP_PAT_REPLACE_ALL] = 3, [OP_PAT_REPLACE_FIRST] = 3,
  [OP_PAT_SPLIT] = 2, [OP_PAT_COUNT] = 2,
  [OP_FOUND] = 1, [OP_FOUND_OF] = 3,
  [OP_FOUND_START] = 1, [OP_FOUND_END] = 1, [OP_FOUND_VALUE] = 1,
  [OP_PIECE] = 1, [OP_PIECE_GAP] = 1, [OP_PIECE_HIT] = 1,
  [OP_FOLD_PIECE] = 3,
  [OP_SHA256_DIGEST] = 0, [OP_SHA256_OF] = 1,
  [OP_SHA256] = 1, [OP_SHA256_TO_BYTES] = 1,
  [OP_HEX_ENCODE] = 1, [OP_HEX_DECODE] = 1,
  [OP_BASE64_ENCODE] = 1, [OP_BASE64_DECODE] = 1,
  [OP_JSON] = 0, [OP_JSON_DEC_OF] = 1,
  [OP_JSON_NULL] = 0, [OP_JSON_BOOL] = 1,
  [OP_JSON_INT] = 1, [OP_JSON_DECIMAL] = 1,
  [OP_JSON_TEXT] = 1, [OP_JSON_ARRAY] = 1,
  [OP_JSON_OBJECT] = 1,
  [OP_JSON_IS_NULL] = 1, [OP_JSON_AS_BOOL] = 1,
  [OP_JSON_AS_INT] = 1, [OP_JSON_AS_DECIMAL] = 1,
  [OP_JSON_AS_TEXT] = 1, [OP_JSON_AS_ARRAY] = 1,
  [OP_JSON_AS_OBJECT] = 1,
  [OP_JSON_FIELD] = 2, [OP_JSON_INDEX] = 2,
  [OP_JSON_DECODE] = 1, [OP_JSON_ERROR] = 1,
  [OP_JSON_PRINT] = 1,
  [OP_FS_PATH] = 0, [OP_FS_PATH_OF] = 1,
  [OP_FS_PATH_MAKE] = 1, [OP_FS_PATH_BYTES] = 1,
  [OP_UTC_TIME] = 0, [OP_UTC_TIME_OF] = 1,
  [OP_UTC_TIME_MICROS] = 1, [OP_UTC_TIME_OF_MICROS] = 1,
  [OP_FORMAT_ISO8601] = 1, [OP_ISO8601_PARSE] = 1,
  [OP_INSTANT] = 0, [OP_INSTANT_OF] = 1,
  [OP_INSTANT_SINCE] = 2,
  [OP_DURATION] = 0, [OP_DURATION_OF] = 1,
  [OP_DURATION_OF_NANOS] = 1, [OP_DURATION_NANOS] = 1,
  [OP_EXIT_CODE] = 0, [OP_EXIT_CODE_OF] = 1,
  [OP_EXIT_CODE_CLAMP] = 1, [OP_EXIT_CODE_NAT] = 1,
  [OP_SCRIPT_BIND] = 4,
  [OP_FS_PATH_JOIN] = 2, [OP_FS_PATH_PARENT] = 1,
  [OP_FS_PATH_NAME] = 1, [OP_FS_PATH_EXT] = 1,
  [OP_FS_GLOB_MATCH] = 2,
  [OP_FS_STAT] = 0, [OP_FS_STAT_OF] = 1,
  [OP_FS_STAT_KIND_CODE] = 1, [OP_FS_STAT_SIZE] = 1,
  [OP_FS_STAT_MODIFIED] = 1, [OP_FS_STAT_MODE] = 1,
  [OP_CMD_SPEC] = 0, [OP_CMD_SPEC_OF] = 1,
  [OP_CMD_SPEC_MAKE] = 4, [OP_CMD_WITH_CWD] = 2,
  [OP_CMD_WITH_ENV] = 3, [OP_CMD_CLEAR_ENV] = 1,
  [OP_HTTP_REQ] = 0, [OP_HTTP_REQ_OF] = 1,
  [OP_HTTP_REQ_MAKE] = 4, [OP_HTTP_WITH_HEADER] = 3,
  [OP_HTTP_RESP] = 0, [OP_HTTP_RESP_OF] = 1,
  [OP_HTTP_RESP_STATUS] = 1, [OP_HTTP_RESP_HEADER] = 2,
  [OP_HTTP_RESP_BODY] = 1,
  [OP_TRUST_ANCHORS] = 0, [OP_TRUST_ANCHORS_OF] = 1,
  [OP_TRUST_PEM_PARSE] = 1, [OP_TRUST_ANCHORS_COUNT] = 1,
  [OP_BYTES_DOT_I16] = 2
};

typedef enum {
  SCRUT_VALUE,
  SCRUT_NEUTRAL
} Scrut;

typedef EvValBuf ValBuf;
typedef EvSpine Spine;

static const Value *oom(Machine *m) {
  diag_fail(m->diag, "OOM", m->def, "the arena limit is reached");
  return NULL;
}

static const Value *internal(Machine *m, const char *what) {
  diag_fail(m->diag, "INTERNAL", m->def, "the evaluator found %s", what);
  return NULL;
}

static int spend(Machine *m, uint64_t steps) {
  if (m->fuel >= steps) {
    m->fuel -= steps;
    return 1;
  }
  m->fuel = 0;
  return diag_fail(m->diag, "EVAL_FUEL", m->def, "the evaluation takes more than %u steps", EVAL_FUEL_STEPS);
}

static int enter(Machine *m) {
  if (m->depth < EVAL_DEPTH_LIMIT) {
    m->depth++;
    return 1;
  }
  return diag_fail(m->diag, "EVAL_DEPTH", m->def, "the evaluation nests deeper than %u levels", EVAL_DEPTH_LIMIT);
}

static Value *new_value(Machine *m, ValKind kind) {
  Value *v = arena_alloc(m->arena, sizeof *v);
  if (v == NULL) {
    oom(m);
    return NULL;
  }
  v->kind = kind;
  v->tag = CLOS_CORE;
  return v;
}

const Value *val_nat(Machine *m, uint64_t n) {
  Value *v = new_value(m, VAL_NAT);
  if (v != NULL)
    v->nat = n;
  return v;
}

const Value *val_int(Machine *m, BigInt n) {
  Value *v = new_value(m, VAL_INT);
  if (v != NULL)
    v->bigint = n;
  return v;
}

const Value *val_text(Machine *m, const unsigned char *bytes, size_t len) {
  Value *v = new_value(m, VAL_TEXT);
  if (v != NULL) {
    v->bytes = bytes;
    v->byte_len = len;
  }
  return v;
}

const Value *val_bytes(Machine *m, const unsigned char *bytes, size_t len) {
  Value *v = new_value(m, VAL_BYTES);
  if (v != NULL) {
    v->bytes = bytes;
    v->byte_len = len;
  }
  return v;
}

const Value *val_var(Machine *m, uint32_t level) {
  Value *v = new_value(m, VAL_VAR);
  if (v != NULL)
    v->nat = level;
  return v;
}

const Value *val_univ(Machine *m, uint64_t level) {
  Value *v = new_value(m, VAL_UNIV);
  if (v != NULL)
    v->nat = level;
  return v;
}

/* The interval is the free De Morgan algebra (R4 (a)). A value is a join
   of conjunctions of literals, in a canonical order (length, then the
   literals), with absorption. ~~i = i, and ~ swaps meet and join. There is
   no rule i /\ ~i = i0: the interval is not Boolean. */

/* 1 when each literal of A is in B. */
static int conj_subset(const IConj *a, const IConj *b) {
  uint32_t i = 0;
  uint32_t j = 0;
  while (i < a->count && j < b->count && a->lits[i] >= b->lits[j]) {
    i += a->lits[i] == b->lits[j];
    j++;
  }
  return i == a->count;
}

static int conj_cmp(const IConj *a, const IConj *b) {
  uint32_t i;
  if (a->count != b->count)
    return a->count < b->count ? -1 : 1;
  for (i = 0; i < a->count; i++)
    if (a->lits[i] != b->lits[i])
      return a->lits[i] < b->lits[i] ? -1 : 1;
  return 0;
}

static int conj_union(Machine *m, const IConj *a, const IConj *b, IConj *out) {
  uint32_t *lits = arena_alloc(m->arena, ((size_t)a->count + b->count + 1u) * sizeof *lits);
  uint32_t i = 0;
  uint32_t j = 0;
  uint32_t k = 0;
  if (lits == NULL) {
    oom(m);
    return 0;
  }
  while (i < a->count || j < b->count) {
    int take_a = j == b->count || (i < a->count && a->lits[i] <= b->lits[j]);
    int take_b = i == a->count || (j < b->count && b->lits[j] <= a->lits[i]);
    lits[k++] = take_a ? a->lits[i] : b->lits[j];
    i += take_a;
    j += take_b;
  }
  out->lits = lits;
  out->count = k;
  return 1;
}

/* The normal form of the join of the N conjunctions CS: absorption, then
   the canonical order. */
static const Value *ival_make(Machine *m, const IConj *cs, uint32_t n) {
  IConj *out = arena_alloc(m->arena, ((size_t)n + 1u) * sizeof *out);
  Value *v;
  uint32_t i;
  uint32_t j;
  uint32_t k = 0;
  int drop;
  if (out == NULL)
    return oom(m);
  for (i = 0; i < n; i++) {
    drop = 0;
    for (j = 0; j < n && !drop; j++)
      drop = j != i && conj_subset(&cs[j], &cs[i]) && (cs[j].count < cs[i].count || j < i);
    for (j = k; j > 0 && !drop && conj_cmp(&out[j - 1u], &cs[i]) > 0; j--)
      out[j] = out[j - 1u];
    out[j] = drop ? out[j] : cs[i];
    k += !drop;
  }
  v = new_value(m, VAL_IVAL);
  if (v == NULL)
    return NULL;
  v->conj = out;
  v->conj_count = k;
  return v;
}

static const Value *ival_lit(Machine *m, uint32_t lit) {
  uint32_t *lits = arena_alloc(m->arena, sizeof *lits);
  IConj c;
  if (lits == NULL)
    return oom(m);
  lits[0] = lit;
  c.lits = lits;
  c.count = 1;
  return ival_make(m, &c, 1);
}

const Value *val_ivar(Machine *m, uint32_t level) {
  return ival_lit(m, level * 2u);
}

const Value *val_iend(Machine *m, int side) {
  IConj c;
  c.lits = NULL;
  c.count = 0;
  return ival_make(m, &c, side != 0 ? 1u : 0u);
}

/* Only a VAL_IVAL has conjunctions. Each other kind reads as the empty face,
   so it must stop here. */
static int ival_ok(Machine *m, const Value *v) {
  return v != NULL && (v->kind == VAL_IVAL || internal(m, "an interval operation on a value that is not an interval term") != NULL);
}

static const Value *ival_join(Machine *m, const Value *a, const Value *b) {
  IConj *cs;
  uint32_t i;
  if (!ival_ok(m, a) || !ival_ok(m, b))
    return NULL;
  cs = arena_alloc(m->arena, ((size_t)a->conj_count + b->conj_count + 1u) * sizeof *cs);
  if (cs == NULL)
    return oom(m);
  for (i = 0; i < a->conj_count; i++)
    cs[i] = a->conj[i];
  for (i = 0; i < b->conj_count; i++)
    cs[a->conj_count + i] = b->conj[i];
  return ival_make(m, cs, a->conj_count + b->conj_count);
}

static const Value *ival_meet(Machine *m, const Value *a, const Value *b) {
  IConj *cs;
  uint32_t i;
  uint32_t j;
  if (!ival_ok(m, a) || !ival_ok(m, b))
    return NULL;
  cs = arena_alloc(m->arena, ((size_t)a->conj_count * b->conj_count + 1u) * sizeof *cs);
  if (cs == NULL)
    return oom(m);
  for (i = 0; i < a->conj_count; i++)
    for (j = 0; j < b->conj_count; j++)
      if (!conj_union(m, &a->conj[i], &b->conj[j], &cs[i * b->conj_count + j]))
        return NULL;
  return ival_make(m, cs, a->conj_count * b->conj_count);
}

/* De Morgan: ~(c1 \/ c2) = ~c1 /\ ~c2 and ~(l1 /\ l2) = ~l1 \/ ~l2. */
static const Value *ival_neg(Machine *m, const Value *a) {
  const Value *out = val_iend(m, 1);
  const Value *flipped;
  uint32_t i;
  uint32_t j;
  if (!ival_ok(m, a))
    return NULL;
  for (i = 0; i < a->conj_count && out != NULL; i++) {
    flipped = val_iend(m, 0);
    for (j = 0; j < a->conj[i].count; j++)
      flipped = ival_join(m, flipped, ival_lit(m, a->conj[i].lits[j] ^ 1u));
    out = ival_meet(m, out, flipped);
  }
  return out;
}

static int ival_equal(const Value *a, const Value *b) {
  uint32_t i;
  if (a->conj_count != b->conj_count)
    return 0;
  for (i = 0; i < a->conj_count; i++)
    if (conj_cmp(&a->conj[i], &b->conj[i]) != 0)
      return 0;
  return 1;
}

int ival_is_end(const Value *v, int side) {
  if (v == NULL || v->kind != VAL_IVAL)
    return 0;
  return side != 0 ? v->conj_count == 1 && v->conj[0].count == 0 : v->conj_count == 0;
}

/* A literal and its negation are adjacent in a sorted conjunction, and the
   literal is the even one. */
static int conj_empty_face(const IConj *c) {
  uint32_t j;
  for (j = 1; j < c->count; j++)
    if ((c->lits[j - 1u] ^ 1u) == c->lits[j])
      return 1;
  return 0;
}

const Value *face_norm(Machine *m, const Value *phi) {
  IConj *cs;
  uint32_t i;
  uint32_t k = 0;
  if (!ival_ok(m, phi))
    return NULL;
  cs = arena_alloc(m->arena, ((size_t)phi->conj_count + 1u) * sizeof *cs);
  if (cs == NULL)
    return oom(m);
  for (i = 0; i < phi->conj_count; i++)
    if (!conj_empty_face(&phi->conj[i]))
      cs[k++] = phi->conj[i];
  return ival_make(m, cs, k);
}

const Value *face_join(Machine *m, const Value *a, const Value *b) {
  return face_norm(m, ival_join(m, a, b));
}

const Value *face_meet(Machine *m, const Value *a, const Value *b) {
  return face_norm(m, ival_meet(m, a, b));
}

static int face_implies(Machine *m, const Value *a, const Value *b) {
  const Value *face = face_norm(m, a);
  const Value *meet = face == NULL ? NULL : face_meet(m, face, b);
  return face != NULL && meet != NULL && ival_equal(face, meet);
}

const Value *ival_face(Machine *m, const Value *r, uint32_t level, int side) {
  /* The literal that the map makes true, and the one it makes false. */
  uint32_t keep = level * 2u + (side != 0 ? 0u : 1u);
  uint32_t kill = keep ^ 1u;
  IConj *cs;
  uint32_t *lits;
  uint32_t i;
  uint32_t j;
  uint32_t n;
  uint32_t k = 0;
  int dead;
  if (!ival_ok(m, r))
    return NULL;
  cs = arena_alloc(m->arena, ((size_t)r->conj_count + 1u) * sizeof *cs);
  if (cs == NULL)
    return oom(m);
  for (i = 0; i < r->conj_count; i++) {
    lits = arena_alloc(m->arena, ((size_t)r->conj[i].count + 1u) * sizeof *lits);
    if (lits == NULL)
      return oom(m);
    dead = 0;
    n = 0;
    for (j = 0; j < r->conj[i].count; j++) {
      dead |= r->conj[i].lits[j] == kill;
      lits[n] = r->conj[i].lits[j];
      n += r->conj[i].lits[j] != keep && r->conj[i].lits[j] != kill;
    }
    cs[k].lits = lits;
    cs[k].count = n;
    k += !dead;
  }
  return ival_make(m, cs, k);
}

int env_face(Machine *m, const Env *env, const IConj *c, const Env **out) {
  const Value **vals;
  const Value *v;
  const Env *e;
  uint32_t n = 0;
  uint32_t i;
  uint32_t j;
  for (e = env; e != NULL; e = e->next)
    n++;
  vals = arena_alloc(m->arena, ((size_t)n + 1u) * sizeof *vals);
  if (vals == NULL) {
    oom(m);
    return 0;
  }
  for (e = env, i = 0; e != NULL; e = e->next, i++) {
    v = e->value;
    for (j = 0; j < c->count && v != NULL && v->kind == VAL_IVAL; j++)
      v = ival_face(m, v, c->lits[j] >> 1u, (c->lits[j] & 1u) == 0u);
    if (v == NULL)
      return 0;
    vals[i] = v;
  }
  *out = NULL;
  for (i = n; i > 0; i--) {
    *out = env_push(m, *out, vals[i - 1u]);
    if (*out == NULL)
      return 0;
  }
  return 1;
}

const Value *val_op(Machine *m, ValKind kind, Op op, uint32_t inst, uint32_t field, const Value *const *args, uint32_t argc) {
  const Value **copy;
  Value *v;
  uint32_t i;
  for (i = 0; i < argc; i++)
    if (args[i] == NULL)
      return NULL;
  copy = arena_alloc(m->arena, ((size_t)argc + 1u) * sizeof *copy);
  if (copy == NULL)
    return oom(m);
  v = new_value(m, kind);
  if (v == NULL)
    return NULL;
  for (i = 0; i < argc; i++)
    copy[i] = args[i];
  v->op = op;
  v->inst = inst;
  v->field = field;
  v->args = copy;
  v->argc = argc;
  return v;
}

static const Value *make(Machine *m, ValKind kind, Op op, uint32_t inst, uint32_t argc, const Value *a, const Value *b, const Value *c) {
  const Value *args[3];
  args[0] = a;
  args[1] = b;
  args[2] = c;
  return val_op(m, kind, op, inst, 0, args, argc);
}

const Value *val_make(Machine *m, Op op, uint32_t inst, uint32_t argc, const Value *a, const Value *b, const Value *c) {
  return make(m, VAL_OP, op, inst, argc, a, b, c);
}

static const Value *constant(Machine *m, Op op) {
  return make(m, VAL_OP, op, 0, 0, NULL, NULL, NULL);
}

static const Value *flag(Machine *m, int yes) {
  return constant(m, yes ? OP_FLAG_YES : OP_FLAG_NO);
}

const Value *val_arrow(Machine *m, const Value *dom, const Value *cod) {
  Value *v;
  if (dom == NULL || cod == NULL)
    return NULL;
  v = new_value(m, VAL_PI);
  if (v == NULL)
    return NULL;
  v->dom = dom;
  v->arg = cod;
  return v;
}

const Value *val_closure(Machine *m, ValKind kind, const char *name, const Value *dom, const Env *env, const Core *body) {
  Value *v;
  if (body == NULL || (dom == NULL && kind != VAL_LAM && kind != VAL_PLAM))
    return NULL;
  v = new_value(m, kind);
  if (v == NULL)
    return NULL;
  v->name = name;
  v->dom = dom;
  v->env = env;
  v->body = body;
  return v;
}

int val_is(const Value *v, Op op) {
  return v != NULL && v->kind == VAL_OP && v->op == op;
}

const Env *env_push(Machine *m, const Env *env, const Value *value) {
  Env *e;
  if (value == NULL)
    return NULL;
  e = arena_alloc(m->arena, sizeof *e);
  if (e == NULL) {
    oom(m);
    return NULL;
  }
  e->value = value;
  e->next = env;
  return e;
}

static const Value *env_lookup(Machine *m, const Env *env, uint32_t index) {
  uint32_t i;
  for (i = 0; i < index && env != NULL; i++)
    env = env->next;
  if (env == NULL)
    return internal(m, "a variable outside its scope");
  return env->value;
}

const Value *def_value(Machine *m, uint32_t index) {
  DefInfo *d;
  if (index >= m->def_count)
    return internal(m, "an unknown definition");
  d = &m->defs[index];
  if (d->value == NULL) {
    if (m->native_apply != NULL && d->native) {
      if (index >= RT_DEF_BIT)
        return internal(m, "too many definitions for the native ABI");
      if (!enter(m))
        return NULL;
      d->value = spend(m, 1u) ? m->native_apply(m, RT_DEF_BIT | index, NULL, 0u, NULL) : NULL;
      m->depth--;
    } else {
      if (d->body == NULL)
        return internal(m, "a definition has no body");
      d->value = eval_core(m, NULL, d->body);
    }
  }
  return d->value;
}

static Scrut scrut_of(const Value *v) {
  switch (v->kind) {
  case VAL_VAR:
  case VAL_APP:
  case VAL_STUCK:
  case VAL_PAPP:
    return SCRUT_NEUTRAL;
  case VAL_NAT:
  case VAL_INT:
  case VAL_TEXT:
  case VAL_BYTES:
  case VAL_UNIV:
  case VAL_LAM:
  case VAL_PI:
  case VAL_SIGMA:
  case VAL_OP:
  case VAL_PLAM:
  case VAL_PATHP:
  case VAL_IVAL:
    return SCRUT_VALUE;
  }
  return SCRUT_VALUE;
}

/* 1 when the scrutinee S stops the operation: a neutral S gives the stuck
   operation. */
static int blocked(Machine *m, const Value *s, Op op, uint32_t inst, uint32_t field, const Value *const *a, uint32_t n, const Value **out) {
  switch (scrut_of(s)) {
  case SCRUT_NEUTRAL:
    *out = val_op(m, VAL_STUCK, op, inst, field, a, n);
    return 1;
  case SCRUT_VALUE:
    return 0;
  }
  return 0;
}

static void buf_init(ValBuf *buf) {
  buf->items = NULL;
  buf->count = 0;
  buf->cap = 0;
}

static int buf_push(Machine *m, ValBuf *buf, const Value *v) {
  const Value **grown;
  uint32_t cap;
  uint32_t i;
  if (v == NULL)
    return 0;
  if (buf->count < buf->cap) {
    buf->items[buf->count++] = v;
    return 1;
  }
  cap = buf->cap == 0 ? 16u : buf->cap * 2u;
  grown = cap <= buf->cap || SIZE_MAX / cap < sizeof *grown ? NULL
    : arena_alloc(m->arena, (size_t)cap * sizeof *grown);
  if (grown == NULL) {
    oom(m);
    return 0;
  }
  for (i = 0; i < buf->count; i++)
    grown[i] = buf->items[i];
  buf->items = grown;
  buf->cap = cap;
  buf->items[buf->count++] = v;
  return 1;
}

static int spine_of(Machine *m, const Value *xs, Spine *out) {
  ValBuf cells;
  buf_init(&cells);
  while (val_is(xs, OP_CONS)) {
    if (!buf_push(m, &cells, xs) || !spend(m, 1))
      return 0;
    xs = xs->args[1];
  }
  out->cells = cells.items;
  out->count = cells.count;
  out->tail = xs;
  return xs != NULL;
}

static const Value *build_list(Machine *m, const Value *const *items, uint32_t count, const Value *tail) {
  const Value *acc = tail;
  uint32_t i;
  for (i = count; i > 0 && acc != NULL; i--)
    acc = make(m, VAL_OP, OP_CONS, 0, 2, items[i - 1u], acc, NULL);
  return acc;
}

/* The end of a list result: nil stays nil, a neutral end gives OP FIRST
   END. */
static const Value *list_tail(Machine *m, const Value *tail, Op op, uint32_t inst, const Value *first) {
  switch (scrut_of(tail)) {
  case SCRUT_NEUTRAL:
    return make(m, VAL_STUCK, op, inst, 2, first, tail, NULL);
  case SCRUT_VALUE:
    break;
  }
  return val_is(tail, OP_NIL) ? tail : internal(m, "a list that does not end in nil");
}

const Value *apply_value(Machine *m, const Value *fn, const Value *arg) {
  Value *v;
  if (fn == NULL || arg == NULL)
    return NULL;
  switch (fn->kind) {
  case VAL_LAM:
    return closure_apply(m, fn, arg);
  case VAL_VAR:
  case VAL_APP:
  case VAL_STUCK:
  case VAL_PAPP:
    v = new_value(m, VAL_APP);
    if (v == NULL)
      return NULL;
    v->dom = fn;
    v->arg = arg;
    return v;
  case VAL_NAT:
  case VAL_INT:
  case VAL_TEXT:
  case VAL_BYTES:
  case VAL_UNIV:
  case VAL_PI:
  case VAL_SIGMA:
  case VAL_OP:
  case VAL_PLAM:
  case VAL_PATHP:
  case VAL_IVAL:
    break;
  }
  return internal(m, "an application of a value that is not a function");
}

static const Value *kan_apply(Machine *m, const Value *k, const Value *r);

/* The CLOS_NATIVE arm (S6 Q-S6-0 (a), Q-S6-5 (a)): one native closure call
   is one level of EVAL_DEPTH and one step of EVAL_FUEL. FIELD is the
   lambda id and ARGS holds the captured free variables. */
static const Value *native_apply(Machine *m, const Value *k, const Value *arg) {
  const Value *out;
  if (m->native_apply == NULL)
    return internal(m, "a native closure with no native module");
  if (!enter(m))
    return NULL;
  out = spend(m, 1u) ? m->native_apply(m, k->field, k->args, k->argc, arg) : NULL;
  m->depth--;
  return out;
}

static const Value *reduce_op(Machine *m, Op op, uint32_t inst, uint32_t field, const Value *const *a, uint32_t n);

int rt_install(Machine *m, RtApplyFn apply) {
  if (m == NULL || apply == NULL)
    return 0;
  m->native_apply = apply;
  return 1;
}

int rt_install_meta(Machine *m, const char *const *names, uint32_t fn_count, const uint32_t *defs, uint32_t def_count) {
  uint32_t i;
  if (m == NULL)
    return 0;
  if ((fn_count > 0u && names == NULL) || (def_count > 0u && defs == NULL))
    return 0;
  for (i = 0u; i < def_count; i++) {
    if (defs[i] >= m->def_count || defs[i] >= RT_DEF_BIT) {
      internal(m, "an unknown native definition");
      return 0;
    }
  }
  for (i = 0u; i < m->def_count; i++)
    m->defs[i].native = 0;
  m->native_names = names;
  m->native_fn_count = fn_count;
  for (i = 0u; i < def_count; i++) {
    m->defs[defs[i]].native = 1;
    m->defs[defs[i]].value = NULL;
  }
  return 1;
}

const Value *rt_closure(Machine *m, uint32_t fn_id, const Value *const *env, uint32_t env_count) {
  Value *v;
  const Value **copy = NULL;
  const char *name = "x";
  uint32_t i;
  if (m == NULL)
    return NULL;
  if (env_count > 0u && env == NULL)
    return NULL;
  for (i = 0; i < env_count; i++) {
    if (env[i] == NULL)
      return NULL;
  }
  if (env_count > 0u) {
    copy = arena_alloc(m->arena, (size_t)env_count * sizeof *copy);
    if (copy == NULL)
      return oom(m);
    memcpy(copy, env, (size_t)env_count * sizeof *copy);
  }
  v = new_value(m, VAL_LAM);
  if (v == NULL)
    return NULL;
  if (fn_id < m->native_fn_count && m->native_names != NULL && m->native_names[fn_id] != NULL)
    name = m->native_names[fn_id];
  v->name = name;
  v->tag = CLOS_NATIVE;
  v->field = fn_id;
  v->args = copy;
  v->argc = env_count;
  return v;
}

const Value *rt_apply(Machine *m, const Value *fn, const Value *arg) {
  if (m == NULL || fn == NULL || arg == NULL)
    return NULL;
  return apply_value(m, fn, arg);
}

uint32_t rt_spend(Machine *m, uint64_t steps) {
  if (m == NULL)
    return 0u;
  return spend(m, steps) ? 1u : 0u;
}

uint32_t rt_enter(Machine *m) {
  if (m == NULL)
    return 0u;
  return enter(m) ? 1u : 0u;
}

void rt_leave(Machine *m) {
  if (m != NULL && m->depth > 0u)
    m->depth--;
}

const Value *rt_none(Machine *m) {
  (void)m;
  return NULL;
}

const Value *rt_global(Machine *m, uint32_t def) {
  if (m == NULL)
    return NULL;
  return def_value(m, def);
}

const Value *rt_nat(Machine *m, uint64_t n) {
  if (m == NULL)
    return NULL;
  return val_nat(m, n);
}

const Value *rt_int_limbs(Machine *m, uint32_t neg, const uint32_t *limbs, uint32_t len) {
  BigInt bi;
  if (m == NULL || (len > 0u && limbs == NULL))
    return NULL;
  if (!bigint_from_limbs(m->arena, neg != 0u ? 1 : 0, limbs, len, &bi))
    return oom(m);
  return val_int(m, bi);
}

static unsigned char *rt_unpack_words(Machine *m, const uint32_t *words, uint32_t byte_len) {
  unsigned char *buf;
  uint32_t k;
  if (m == NULL || (byte_len > 0u && words == NULL))
    return NULL;
  buf = arena_alloc(m->arena, (size_t)byte_len + 1u);
  if (buf == NULL) {
    oom(m);
    return NULL;
  }
  for (k = 0u; k < byte_len; k++)
    buf[k] = (unsigned char)((words[k / 4u] >> (8u * (k % 4u))) & 0xffu);
  return buf;
}

const Value *rt_text(Machine *m, const uint32_t *words, uint32_t byte_len) {
  unsigned char *buf = rt_unpack_words(m, words, byte_len);
  if (buf == NULL)
    return NULL;
  if (!utf8_valid(buf, (size_t)byte_len))
    return internal(m, "invalid UTF-8 in a native text literal");
  return val_text(m, buf, (size_t)byte_len);
}

const Value *rt_bytes(Machine *m, const uint32_t *words, uint32_t byte_len) {
  unsigned char *buf = rt_unpack_words(m, words, byte_len);
  if (buf == NULL)
    return NULL;
  return val_bytes(m, buf, (size_t)byte_len);
}

const Value *rt_univ(Machine *m, uint64_t level) {
  if (m == NULL)
    return NULL;
  return val_univ(m, level);
}

const Value *rt_op(Machine *m, uint32_t op, uint32_t inst, uint32_t field, const Value *const *args, uint32_t argc) {
  uint32_t i;
  if (m == NULL || (argc > 0u && args == NULL))
    return NULL;
  for (i = 0u; i < argc; i++) {
    if (args[i] == NULL)
      return NULL;
  }
  if (op > (uint32_t)OP_TRANSP_BACK)
    return internal(m, "an unknown native operation");
  return reduce_op(m, (Op)op, inst, field, args, argc);
}

uint32_t rt_fin_pick(Machine *m, const Value *scrutinee, uint32_t ncases) {
  uint32_t err = ncases < UINT32_MAX ? ncases + 1u : UINT32_MAX;
  if (m == NULL || scrutinee == NULL)
    return err;
  if (scrutinee->kind != VAL_NAT)
    return ncases;
  if (scrutinee->nat < (uint64_t)ncases)
    return (uint32_t)scrutinee->nat;
  internal(m, "a Fin case on a value out of range");
  return err;
}

static uint32_t block_ctors(const Machine *m, const FamilyInfo *f);
static uint32_t field_sort(const FieldInfo *field, uint32_t family);
static const Value *fold_fun_field(Machine *m, uint32_t family, const Value *const *cases, uint32_t ncases, const FieldInfo *info, const Value *k);
static const Value *fold_family(Machine *m, uint32_t family, const Value *const *cases, uint32_t ncases, const Value *x);
static int unfold_end(Machine *m, const Value *g, uint64_t left, const Value *seed, const Value *r, const Value **tail);

uint32_t rt_nat_get(Machine *m, const Value *v, uint64_t *out) {
  if (m == NULL || v == NULL || out == NULL || v->kind != VAL_NAT)
    return 0u;
  *out = v->nat;
  return 1u;
}

const Value *const *rt_list_heads(Machine *m, const Value *f, const Value *z, const Value *xs, uint64_t *count, const Value **base) {
  Spine s;
  const Value **heads;
  uint32_t slots;
  uint32_t i;
  if (m == NULL || f == NULL || z == NULL || xs == NULL || count == NULL || base == NULL)
    return NULL;
  *count = 0u;
  *base = NULL;
  if (!spine_of(m, xs, &s))
    return NULL;
  switch (scrut_of(s.tail)) {
  case SCRUT_NEUTRAL:
    *base = make(m, VAL_STUCK, OP_FOLD_LIST, 0, 3, f, z, s.tail);
    break;
  case SCRUT_VALUE:
    *base = val_is(s.tail, OP_NIL) ? z : internal(m, "a list that does not end in nil");
    break;
  }
  if (*base == NULL)
    return NULL;
  slots = s.count > 0u ? s.count : 1u;
  heads = arena_alloc(m->arena, (size_t)slots * sizeof *heads);
  if (heads == NULL) {
    *base = NULL;
    oom(m);
    return NULL;
  }
  heads[0] = NULL;
  for (i = 0u; i < s.count; i++)
    heads[i] = s.cells[i]->args[0];
  *count = (uint64_t)s.count;
  return heads;
}

const Value *const *rt_map_view(Machine *m, const Value *mp, uint64_t *count) {
  static const Value *const EMPTY_MAP[1] = { NULL };
  uint32_t entries;
  if (m == NULL || mp == NULL || count == NULL)
    return NULL;
  *count = 0u;
  if (scrut_of(mp) != SCRUT_VALUE || !val_is(mp, OP_GMAP_OF) || mp->argc % 2u != 0u)
    return NULL;
  entries = mp->argc / 2u;
  if (entries == 0u)
    return EMPTY_MAP;
  if (mp->args == NULL)
    return NULL;
  *count = (uint64_t)entries;
  return mp->args;
}

uint32_t rt_unfold_step(Machine *m, const Value *g, uint64_t left, const Value *seed, const Value *r, const Value **item, const Value **next, const Value **tail) {
  if (m == NULL || g == NULL || seed == NULL || r == NULL || item == NULL || next == NULL || tail == NULL)
    return 2u;
  *item = NULL;
  *next = NULL;
  *tail = NULL;
  if (unfold_end(m, g, left, seed, r, tail))
    return *tail != NULL ? 1u : 2u;
  if (!val_is(r, OP_SOME) || r->argc < 1u || r->args[0] == NULL
      || !val_is(r->args[0], OP_PAIR) || r->args[0]->argc < 2u
      || r->args[0]->args[0] == NULL || r->args[0]->args[1] == NULL) {
    internal(m, "an unfold step that is not an Option of a pair");
    return 2u;
  }
  *item = r->args[0]->args[0];
  *next = r->args[0]->args[1];
  return 0u;
}

const Value *rt_list_build(Machine *m, const Value *const *items, uint64_t count, const Value *tail) {
  uint32_t i;
  if (m == NULL || tail == NULL)
    return NULL;
  if (count > 0u && items == NULL)
    return NULL;
  if (count > (uint64_t)UINT32_MAX)
    return oom(m);
  for (i = 0u; i < (uint32_t)count; i++) {
    if (items[i] == NULL)
      return NULL;
  }
  return build_list(m, items, (uint32_t)count, tail);
}

const Value *rt_nil(Machine *m) {
  if (m == NULL)
    return NULL;
  return constant(m, OP_NIL);
}

uint32_t rt_ctor_plain(Machine *m, const Value *x, uint32_t family, uint32_t base, uint32_t ncases, uint32_t *inst) {
  const FamilyInfo *fam;
  const CtorInfo *ctor;
  uint32_t bctors;
  uint32_t i;
  if (m == NULL || x == NULL || inst == NULL)
    return 0u;
  if (scrut_of(x) != SCRUT_VALUE || !val_is(x, OP_CTOR))
    return 0u;
  if (x->inst >= m->ctor_count || family >= m->family_count)
    return 0u;
  fam = &m->families[family];
  ctor = &m->ctors[x->inst];
  if (fam->block_first >= m->family_count || fam->block_count == 0u
      || fam->block_first + fam->block_count > m->family_count)
    return 0u;
  if (m->families[fam->block_first].first_ctor != base)
    return 0u;
  bctors = block_ctors(m, fam);
  if (ctor->family != family || x->inst < base || x->inst - base >= ncases || x->inst - base >= bctors)
    return 0u;
  if (ctor->interval_count != 0u || x->argc != fam->param_count + ctor->field_count)
    return 0u;
  for (i = 0u; i < ctor->field_count; i++) {
    if (!ctor->fields[i].recursive && !ctor->fields[i].fun && ctor->fields[i].path)
      return 0u;
  }
  *inst = x->inst;
  return 1u;
}

const Value *rt_arg(Machine *m, const Value *x, uint32_t k) {
  if (m == NULL || x == NULL)
    return NULL;
  if (x->args == NULL || k >= x->argc)
    return internal(m, "a native argument index out of range");
  return x->args[k];
}

const Value *rt_fold_node(Machine *m, uint32_t family, const Value *const *cases, uint32_t ncases, const Value *x) {
  uint32_t i;
  if (m == NULL || cases == NULL || x == NULL)
    return NULL;
  if (family >= m->family_count)
    return internal(m, "a fold of a value that is not in the family");
  if (ncases == UINT32_MAX || (m->families[family].block_count > 1u && ncases < m->families[family].block_count))
    return internal(m, "a fold with invalid case count");
  for (i = 0u; i <= ncases; i++) {
    if (cases[i] == NULL)
      return NULL;
  }
  return fold_family(m, family, cases, ncases, x);
}

const Value *rt_fold_fun(Machine *m, uint32_t family, const Value *const *cases, uint32_t ncases, uint32_t inst, uint32_t field, const Value *k) {
  const CtorInfo *ctor;
  uint32_t target;
  uint32_t i;
  if (m == NULL || cases == NULL || k == NULL)
    return NULL;
  if (family >= m->family_count || inst >= m->ctor_count)
    return internal(m, "an out-of-range native fold field");
  ctor = &m->ctors[inst];
  if (ctor->family != family || field >= ctor->field_count || !ctor->fields[field].fun)
    return internal(m, "an out-of-range native fold field");
  target = field_sort(&ctor->fields[field], family);
  if (target >= m->family_count || ncases == UINT32_MAX
      || (m->families[target].block_count > 1u && ncases < m->families[target].block_count))
    return internal(m, "a fold with invalid case count");
  for (i = 0u; i <= ncases; i++) {
    if (cases[i] == NULL)
      return NULL;
  }
  return fold_fun_field(m, family, cases, ncases, &ctor->fields[field], k);
}

const Value **rt_slots(Machine *m, uint32_t n) {
  uint32_t want;
  const Value **arr;
  if (m == NULL)
    return NULL;
  want = n > 0u ? n : 1u;
  if ((size_t)want > SIZE_MAX / sizeof *arr) {
    oom(m);
    return NULL;
  }
  arr = arena_alloc(m->arena, (size_t)want * sizeof *arr);
  if (arr == NULL) {
    oom(m);
    return NULL;
  }
  memset(arr, 0, (size_t)want * sizeof *arr);
  return arr;
}

uint32_t *rt_words(Machine *m, uint32_t n) {
  uint32_t want;
  uint32_t *arr;
  if (m == NULL)
    return NULL;
  want = n > 0u ? n : 1u;
  if ((size_t)want > SIZE_MAX / sizeof *arr) {
    oom(m);
    return NULL;
  }
  arr = arena_alloc(m->arena, (size_t)want * sizeof *arr);
  if (arr == NULL) {
    oom(m);
    return NULL;
  }
  memset(arr, 0, (size_t)want * sizeof *arr);
  return arr;
}

struct FoldGc *rt_fold_begin(Machine *m) {
  FoldGc *g;
  if (m == NULL || m->fold_gc == NULL || m->arena == NULL || m->arena->reserve == NULL)
    return NULL;
  g = arena_alloc(m->arena, sizeof *g);
  if (g == NULL)
    return NULL;
  ev_fold_begin(m, g);
  return g;
}

const Value *rt_fold_step(Machine *m, struct FoldGc *g, const Value *acc) {
  return ev_fold_step(m, g, acc);
}

const Value *closure_apply(Machine *m, const Value *binder, const Value *arg) {
  const Env *env;
  if (binder == NULL || arg == NULL)
    return NULL;
  if ((binder->kind == VAL_PLAM || binder->kind == VAL_PATHP) && !ival_ok(m, arg))
    return NULL;
  if (binder->tag == CLOS_NATIVE)
    return native_apply(m, binder, arg);
  if (binder->tag != CLOS_CORE)
    return kan_apply(m, binder, arg);
  if (binder->body == NULL)
    return binder->arg;
  env = env_push(m, binder->env, arg);
  if (env == NULL)
    return NULL;
  return eval_core(m, env, binder->body);
}

const Value *path_apply(Machine *m, const Value *p, const Value *r, const Value *a, const Value *b) {
  Value *v;
  const Value **ends;
  if (p == NULL || !ival_ok(m, r))
    return NULL;
  if (p->kind == VAL_PLAM)
    return closure_apply(m, p, r);
  if (scrut_of(p) != SCRUT_NEUTRAL)
    return internal(m, "a path application of a value that is not a path");
  /* The end point rule: a neutral path at i0 or i1 is its end. */
  if (ival_is_end(r, 0) && a != NULL)
    return a;
  if (ival_is_end(r, 1) && b != NULL)
    return b;
  ends = arena_alloc(m->arena, 2u * sizeof *ends);
  v = new_value(m, VAL_PAPP);
  if (ends == NULL || v == NULL)
    return oom(m);
  ends[0] = a;
  ends[1] = b;
  v->dom = p;
  v->arg = r;
  v->args = ends;
  v->argc = 2;
  return v;
}

static const Value *reduce_part(Machine *m, Op op, const Value *const *a, uint32_t n, Op ctor, uint32_t index) {
  const Value *out;
  if (blocked(m, a[0], op, 0, 0, a, n, &out))
    return out;
  if (!val_is(a[0], ctor))
    return internal(m, "a projection of a value of the wrong type");
  return a[0]->args[index];
}

static const Value *reduce_either(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  if (blocked(m, a[2], OP_EITHER, 0, 0, a, n, &out))
    return out;
  if (val_is(a[2], OP_INL))
    return apply_value(m, a[0], a[2]->args[0]);
  if (val_is(a[2], OP_INR))
    return apply_value(m, a[1], a[2]->args[0]);
  return internal(m, "an either of a value that is not a Sum");
}

/* elim P c1 .. cn x with n = INST + 2. On a neutral or a
   formal hcomp at Sum or Unit, elim stays neutral. FIELD is 0 at Sum
   and Unit, and the family + 1 at a domain family (S7 B1). */
static const Value *elim_family(Machine *m, uint32_t family, const Value *const *a, uint32_t n);

static const Value *reduce_elim(Machine *m, uint32_t inst, uint32_t field, const Value *const *a, uint32_t n) {
  const Value *x = a[n - 1u];
  const Value *out;
  if (field != 0u)
    return elim_family(m, field - 1u, a, n);
  if (blocked(m, x, OP_ELIM, inst, 0, a, n, &out))
    return out;
  if (val_is(x, OP_HCOMP))
    return val_op(m, VAL_STUCK, OP_ELIM, inst, 0, a, n);
  if (inst == 2u && val_is(x, OP_INL))
    return apply_value(m, a[1], x->args[0]);
  if (inst == 2u && val_is(x, OP_INR))
    return apply_value(m, a[2], x->args[0]);
  if (inst == 1u && val_is(x, OP_UNIT_VAL))
    return a[1];
  return internal(m, "an elim of a value that is not a Sum or Unit");
}

static const Value *reduce_option(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  if (blocked(m, a[2], OP_OPTION_ELIM, 0, 0, a, n, &out))
    return out;
  if (val_is(a[2], OP_NONE))
    return a[0];
  if (val_is(a[2], OP_SOME))
    return apply_value(m, a[1], a[2]->args[0]);
  return internal(m, "an option of a value that is not an Option");
}

static const Value *reduce_pure(Machine *m, uint32_t inst, const Value *x) {
  switch ((Carrier)inst) {
  case CARRIER_OPTION:
    return make(m, VAL_OP, OP_SOME, 0, 1, x, NULL, NULL);
  case CARRIER_LIST:
    return make(m, VAL_OP, OP_CONS, 0, 2, x, constant(m, OP_NIL), NULL);
  case CARRIER_SUM:
    return make(m, VAL_OP, OP_INR, 0, 1, x, NULL, NULL);
  }
  return internal(m, "an unknown carrier");
}

static const Value *map_list(Machine *m, const Value *f, const Value *xs) {
  Spine s;
  ValBuf out;
  uint32_t i;
  if (!spine_of(m, xs, &s))
    return NULL;
  buf_init(&out);
  for (i = 0; i < s.count; i++)
    if (!buf_push(m, &out, apply_value(m, f, s.cells[i]->args[0])))
      return NULL;
  return build_list(m, out.items, out.count, list_tail(m, s.tail, OP_MAP, CARRIER_LIST, f));
}

static const Value *reduce_map(Machine *m, uint32_t inst, const Value *const *a, uint32_t n) {
  const Value *x = a[1];
  const Value *out;
  if (blocked(m, x, OP_MAP, inst, 0, a, n, &out))
    return out;
  switch ((Carrier)inst) {
  case CARRIER_OPTION:
    return val_is(x, OP_SOME) ? make(m, VAL_OP, OP_SOME, 0, 1, apply_value(m, a[0], x->args[0]), NULL, NULL) : x;
  case CARRIER_SUM:
    return val_is(x, OP_INR) ? make(m, VAL_OP, OP_INR, 0, 1, apply_value(m, a[0], x->args[0]), NULL, NULL) : x;
  case CARRIER_LIST:
    return map_list(m, a[0], x);
  }
  return internal(m, "an unknown carrier");
}

static int buf_append(Machine *m, ValBuf *buf, const Spine *s) {
  uint32_t i;
  for (i = 0; i < s->count; i++)
    if (!buf_push(m, buf, s->cells[i]->args[0]))
      return 0;
  return 1;
}

/* A list bind concatenates the lists F X. A neutral end in any of them
   leaves the whole bind stuck. */
static const Value *bind_list(Machine *m, const Value *const *a, uint32_t n) {
  Spine s;
  Spine t;
  ValBuf out;
  uint32_t i;
  if (!spine_of(m, a[0], &s))
    return NULL;
  if (scrut_of(s.tail) == SCRUT_NEUTRAL)
    return val_op(m, VAL_STUCK, OP_BIND, CARRIER_LIST, 0, a, n);
  buf_init(&out);
  for (i = 0; i < s.count; i++) {
    if (!spine_of(m, apply_value(m, a[1], s.cells[i]->args[0]), &t) || !buf_append(m, &out, &t))
      return NULL;
    if (scrut_of(t.tail) == SCRUT_NEUTRAL)
      return val_op(m, VAL_STUCK, OP_BIND, CARRIER_LIST, 0, a, n);
  }
  return build_list(m, out.items, out.count, list_tail(m, s.tail, OP_BIND, CARRIER_LIST, a[1]));
}

static const Value *reduce_bind(Machine *m, uint32_t inst, const Value *const *a, uint32_t n) {
  const Value *x = a[0];
  const Value *out;
  if (blocked(m, x, OP_BIND, inst, 0, a, n, &out))
    return out;
  switch ((Carrier)inst) {
  case CARRIER_OPTION:
    return val_is(x, OP_SOME) ? apply_value(m, a[1], x->args[0]) : x;
  case CARRIER_SUM:
    return val_is(x, OP_INR) ? apply_value(m, a[1], x->args[0]) : x;
  case CARRIER_LIST:
    return bind_list(m, a, n);
  }
  return internal(m, "an unknown carrier");
}

/* fold step z n: step applied n times to z. */
static const Value *reduce_fold_nat(Machine *m, const Value *const *a, uint32_t n) {
  const Value *acc = a[1];
  const Value *out;
  FoldGc gc;
  uint64_t k;
  if (blocked(m, a[2], OP_FOLD_NAT, 0, 0, a, n, &out))
    return out;
  if (a[2]->kind != VAL_NAT)
    return internal(m, "a fold of a value that is not a Nat");
  ev_fold_begin(m, &gc);
  for (k = 0; k < a[2]->nat && acc != NULL; k++) {
    acc = spend(m, 1) ? apply_value(m, a[0], acc) : NULL;
    if (acc != NULL)
      acc = ev_fold_step(m, &gc, acc);
  }
  return acc;
}

/* fold f z xs: the right fold. The end of the list is folded first. */
static const Value *reduce_fold_list(Machine *m, const Value *const *a) {
  const Value *acc = NULL;
  Spine s;
  FoldGc gc;
  uint32_t i;
  if (!spine_of(m, a[2], &s))
    return NULL;
  switch (scrut_of(s.tail)) {
  case SCRUT_NEUTRAL:
    acc = make(m, VAL_STUCK, OP_FOLD_LIST, 0, 3, a[0], a[1], s.tail);
    break;
  case SCRUT_VALUE:
    acc = val_is(s.tail, OP_NIL) ? a[1] : internal(m, "a list that does not end in nil");
    break;
  }
  ev_fold_begin(m, &gc);
  for (i = s.count; i > 0 && acc != NULL; i--) {
    acc = apply_value(m, apply_value(m, a[0], s.cells[i - 1u]->args[0]), acc);
    if (acc != NULL)
      acc = ev_fold_step(m, &gc, acc);
  }
  return acc;
}

/* The number of constructors of the block of F (S6), or of F. */
static uint32_t block_ctors(const Machine *m, const FamilyInfo *f) {
  const FamilyInfo *last = &m->families[f->block_first + f->block_count - 1u];
  return f->block_count > 1u ? last->first_ctor + last->ctor_count - m->families[f->block_first].first_ctor : f->ctor_count;
}

/* The result type of a fold at FAMILY: CASES[NCASES], or for a block of n
   sorts (S6) the target of FAMILY in the n targets before it. */
static const Value *fold_res(const Machine *m, uint32_t family, const Value *const *cases, uint32_t ncases) {
  const FamilyInfo *f = &m->families[family];
  return f->block_count > 1u ? cases[ncases - f->block_count + (family - f->block_first)] : cases[ncases];
}

static Core *new_core(Machine *m, CoreKind kind);

/* The sort of the recursive or function field FIELD of a constructor of
   FAMILY: the head of its type (or Pi codomain), a sort of the block (S6). */
static uint32_t field_sort(const FieldInfo *field, uint32_t family) {
  const Core *t;
  if (field->has_sort)
    return field->sort;
  if (field->type == NULL)
    return family;
  t = field->path ? field->type->b : field->type;
  while (field->fun && t != NULL && t->kind == CORE_PI)
    t = t->b;
  return t != NULL && t->kind == CORE_OP && t->op == OP_FAMILY ? t->inst : family;
}

/* Core term `((var(fn_index) var(arity - 1)) ... var(0))` under ARITY binders. */
static const Core *fun_app_core(Machine *m, uint32_t fn_index, uint32_t arity) {
  Core *app = new_core(m, CORE_VAR);
  uint32_t j;
  if (app == NULL)
    return NULL;
  app->index = fn_index;
  for (j = 0; j < arity; j++) {
    Core *arg = new_core(m, CORE_VAR);
    Core *next = new_core(m, CORE_APP);
    if (arg == NULL || next == NULL)
      return NULL;
    arg->index = arity - 1u - j;
    next->a = app;
    next->b = arg;
    app = next;
  }
  return app;
}

/* Wraps BODY in INFO->fun_arity lambdas closing over ENV (Q-S2-1). */
static const Value *fun_wrap(Machine *m, const FieldInfo *info, const Env *env, const Core *body) {
  uint32_t arity = info->fun_arity;
  const char **names = arena_alloc(m->arena, (size_t)arity * sizeof *names);
  const Core *ft = info->type;
  uint32_t j;
  if (body == NULL || env == NULL || names == NULL)
    return names == NULL ? oom(m) : NULL;
  for (j = 0; j < arity; j++) {
    names[j] = ft != NULL && ft->kind == CORE_PI && ft->name != NULL ? ft->name : "e";
    ft = ft != NULL && ft->kind == CORE_PI ? ft->b : ft;
  }
  for (j = arity; j > 1u; j--) {
    Core *lam = new_core(m, CORE_LAM);
    if (lam == NULL)
      return NULL;
    lam->name = names[j - 1u];
    lam->b = body;
    body = lam;
  }
  return val_closure(m, VAL_LAM, names[0], NULL, env, body);
}

/* A function field K : (b1 : B1) -> ... -> (bn : Bn) -> F ps idx through a
   fold (Q-S2-1): fun b1 .. bn => fold cases... res (K b1 .. bn). */
static const Value *fold_fun_field(Machine *m, uint32_t family, const Value *const *cases, uint32_t ncases, const FieldInfo *info, const Value *k) {
  uint32_t target = field_sort(info, family);
  uint32_t arity = info->fun_arity;
  const Value *res = fold_res(m, target, cases, ncases);
  const Env *env = k == NULL ? NULL : env_push(m, NULL, k);
  const Core **args = arena_alloc(m->arena, ((size_t)ncases + 2u) * sizeof *args);
  Core *body = new_core(m, CORE_OP);
  Core *var;
  uint32_t i;
  if (k == NULL || res == NULL)
    return NULL;
  if (args == NULL || body == NULL)
    return args == NULL ? oom(m) : NULL;
  for (i = 0; i < ncases && env != NULL; i++) {
    env = env_push(m, env, cases[i]);
    var = new_core(m, CORE_VAR);
    if (var == NULL)
      return NULL;
    var->index = arity + (ncases - i);
    args[i] = var;
  }
  env = env == NULL ? NULL : env_push(m, env, res);
  var = new_core(m, CORE_VAR);
  if (var == NULL)
    return NULL;
  var->index = arity;
  args[ncases] = var;
  args[ncases + 1u] = fun_app_core(m, arity + ncases + 1u, arity);
  if (args[ncases + 1u] == NULL)
    return NULL;
  body->op = OP_FOLD_FAMILY;
  body->inst = target;
  body->args = args;
  body->argc = ncases + 2u;
  return fun_wrap(m, info, env, body);
}

/* A function field K : (b1 : B1) -> ... -> (bn : Bn) -> F ps idx through an
   elim (Q-S2-1): fun b1 .. bn => elim P cases... (K b1 .. bn). */
static const Value *elim_fun_field(Machine *m, uint32_t family, const Value *const *a, uint32_t n, const FieldInfo *info, const Value *k) {
  uint32_t arity = info->fun_arity;
  uint32_t keep = n - 1u;
  const Env *env = k == NULL ? NULL : env_push(m, NULL, k);
  const Core **args = arena_alloc(m->arena, (size_t)n * sizeof *args);
  Core *body = new_core(m, CORE_OP);
  Core *var;
  uint32_t i;
  if (k == NULL)
    return NULL;
  if (args == NULL || body == NULL)
    return args == NULL ? oom(m) : NULL;
  for (i = 0; i < keep && env != NULL; i++) {
    env = env_push(m, env, a[i]);
    var = new_core(m, CORE_VAR);
    if (var == NULL)
      return NULL;
    var->index = arity + (keep - 1u - i);
    args[i] = var;
  }
  args[keep] = fun_app_core(m, arity + keep, arity);
  if (args[keep] == NULL)
    return NULL;
  body->op = OP_ELIM;
  body->inst = n - 2u;
  body->field = family + 1u;
  body->args = args;
  body->argc = n;
  return fun_wrap(m, info, env, body);
}

/* CASES holds NCASES cases, then the result type RES at CASES[NCASES]. A
   block fold (S6) has the targets of its sorts at the end of the cases,
   and RES is the target of FAMILY. */
static const Value *stuck_fold(Machine *m, uint32_t family, const Value *const *cases, uint32_t ncases, const Value *x) {
  const Value **args = arena_alloc(m->arena, ((size_t)ncases + 2u) * sizeof *args);
  uint32_t i;
  if (args == NULL)
    return oom(m);
  for (i = 0; i < ncases; i++)
    args[i] = cases[i];
  args[ncases] = fold_res(m, family, cases, ncases);
  args[ncases + 1u] = x;
  return val_op(m, VAL_STUCK, OP_FOLD_FAMILY, family, 0, args, ncases + 2u);
}

static const Value *fold_path(Machine *m, uint32_t family, const Value *const *cases, uint32_t ncases, const Value *x, const Value *p);
static const Value *fold_hcomp(Machine *m, uint32_t family, const Value *const *cases, uint32_t ncases, const Value *x);
static const Value *fold_path_field(Machine *m, uint32_t family, const Value *const *cases, uint32_t ncases, const Value *x, uint32_t field);
static const Value *fold_square(Machine *m, uint32_t family, const Value *const *cases, uint32_t ncases, const Value *x, const Value *s);
static const Value *kan_closure4(Machine *m, ValKind kind, ClosTag tag, uint32_t field, uint32_t argc, const Value *x, const Value *y, const Value *z, const Value *w);

/* fold case... x over a domain family: the case of the constructor of X,
   applied to its fields. A recursive field and a path field (S4 item 14)
   arrive folded. CASES holds
   NCASES cases, then the result type RES. A formal hcomp goes to
   fold_hcomp. */
static const Value *fold_family(Machine *m, uint32_t family, const Value *const *cases, uint32_t ncases, const Value *x) {
  const FamilyInfo *fam;
  const CtorInfo *ctor;
  const Value *acc;
  const Value *field;
  uint32_t base;
  uint32_t i;
  if (x == NULL)
    return NULL;
  switch (scrut_of(x)) {
  case SCRUT_NEUTRAL:
    return stuck_fold(m, family, cases, ncases, x);
  case SCRUT_VALUE:
    break;
  }
  if (val_is(x, OP_HCOMP) && x->argc == 4u)
    return fold_hcomp(m, family, cases, ncases, x);
  if (!val_is(x, OP_CTOR) || x->inst >= m->ctor_count || family >= m->family_count)
    return internal(m, "a fold of a value that is not in the family");
  fam = &m->families[family];
  ctor = &m->ctors[x->inst];
  /* The constructor slots of a block are contiguous (S6). */
  base = m->families[fam->block_first].first_ctor;
  if (ctor->family != family || x->inst < base || x->inst - base >= ncases || x->argc != fam->param_count + ctor->field_count + ctor->interval_count)
    return internal(m, "a fold of a constructor of another family");
  if (ctor->interval_count > 2u)
    return internal(m, "a fold of a constructor with more than 2 interval fields");
  if (!enter(m))
    return NULL;
  acc = cases[x->inst - base];
  for (i = 0; i < ctor->field_count && acc != NULL; i++) {
    field = x->args[fam->param_count + i];
    acc = apply_value(m, acc, ctor->fields[i].recursive ? fold_family(m, field_sort(&ctor->fields[i], family), cases, ncases, field) : ctor->fields[i].fun ? fold_fun_field(m, family, cases, ncases, &ctor->fields[i], field) : ctor->fields[i].path ? fold_path_field(m, family, cases, ncases, x, i) : field);
  }
  if (ctor->interval_count == 1u && acc != NULL)
    acc = fold_path(m, family, cases, ncases, x, acc);
  if (ctor->interval_count == 2u && acc != NULL)
    acc = fold_square(m, family, cases, ncases, x, acc);
  m->depth--;
  return acc;
}

/* (case args') @ r for the path constructor value X at the interval R (S4
   R4 (a)). P is the case at the folded fields. The ends are the folds of
   X at i0 and i1, for a neutral P. */
static const Value *fold_path(Machine *m, uint32_t family, const Value *const *cases, uint32_t ncases, const Value *x, const Value *p) {
  const Value *ends[2];
  const Value **a;
  uint32_t i;
  int side;
  for (side = 0; side < 2; side++) {
    a = arena_alloc(m->arena, (size_t)x->argc * sizeof *a);
    if (a == NULL)
      return oom(m);
    for (i = 0; i + 1u < x->argc; i++)
      a[i] = x->args[i];
    a[x->argc - 1u] = val_iend(m, side);
    ends[side] = fold_family(m, family, cases, ncases, val_ctor(m, x->inst, a, x->argc));
  }
  return path_apply(m, p, x->args[x->argc - 1u], ends[0], ends[1]);
}

/* The constructor value X with its 2 interval fields set to R1 and R2. At
   an end it reduces to its boundary. */
static const Value *ctor_at2(Machine *m, const Value *x, const Value *r1, const Value *r2) {
  const Value **a = arena_alloc(m->arena, (size_t)x->argc * sizeof *a);
  uint32_t i;
  if (a == NULL || r1 == NULL || r2 == NULL)
    return a == NULL ? oom(m) : NULL;
  for (i = 0; i + 2u < x->argc; i++)
    a[i] = x->args[i];
  a[x->argc - 2u] = r1;
  a[x->argc - 1u] = r2;
  return val_ctor(m, x->inst, a, x->argc);
}

/* (case args') @ r1 @ r2 for the constructor value X with 2 interval
   fields (S4 item 15). S is the case at the folded fields, a square. For
   a neutral S, the outer ends are the folds of X at i0 and i1 in the
   first interval field, as paths in the second (CLOS_FOLD_FACE); the
   inner ends are the folds of X at r1 and i0, i1. */
static const Value *fold_square(Machine *m, uint32_t family, const Value *const *cases, uint32_t ncases, const Value *x, const Value *s) {
  const Value *stuck = stuck_fold(m, family, cases, ncases, x);
  const Value *r1 = x->args[x->argc - 2u];
  const Value *outer[2];
  const Value *inner[2];
  int side;
  for (side = 0; side < 2; side++) {
    outer[side] = kan_closure4(m, VAL_PLAM, CLOS_FOLD_FACE, family, 3u, x, val_iend(m, side), stuck, NULL);
    inner[side] = fold_family(m, family, cases, ncases, ctor_at2(m, x, r1, val_iend(m, side)));
    if (outer[side] == NULL || inner[side] == NULL)
      return NULL;
  }
  return path_apply(m, path_apply(m, s, r1, outer[0], outer[1]), x->args[x->argc - 1u], inner[0], inner[1]);
}

/* A neutral elim over the domain family FAMILY. A holds the
   motive, the N - 2 cases and the scrutinee at A[N - 1]. */
static const Value *stuck_elim(Machine *m, uint32_t family, const Value *const *a, uint32_t n) {
  return val_op(m, VAL_STUCK, OP_ELIM, n - 2u, family + 1u, a, n);
}

/* The elim A[0 .. N - 1] at X in place of the scrutinee A[N - 1]. */
static const Value *elim_at(Machine *m, uint32_t family, const Value *const *a, uint32_t n, const Value *x) {
  const Value **b = arena_alloc(m->arena, (size_t)n * sizeof *b);
  uint32_t i;
  if (b == NULL)
    return oom(m);
  for (i = 0; i + 1u < n; i++)
    b[i] = a[i];
  b[n - 1u] = x;
  return elim_family(m, family, b, n);
}

/* (case fields) @ r for the path constructor value x = A[N - 1] at r. P is
   the case at the fields. The ends are the elims of x at i0 and i1, for a
   neutral P (as fold_path). */
static const Value *elim_path(Machine *m, uint32_t family, const Value *const *a, uint32_t n, const Value *p) {
  const Value *x = a[n - 1u];
  const Value *ends[2];
  const Value **b;
  uint32_t i;
  int side;
  for (side = 0; side < 2; side++) {
    b = arena_alloc(m->arena, (size_t)x->argc * sizeof *b);
    if (b == NULL)
      return oom(m);
    for (i = 0; i + 1u < x->argc; i++)
      b[i] = x->args[i];
    b[x->argc - 1u] = val_iend(m, side);
    ends[side] = elim_at(m, family, a, n, val_ctor(m, x->inst, b, x->argc));
  }
  return path_apply(m, p, x->args[x->argc - 1u], ends[0], ends[1]);
}

/* (case fields) @ r1 @ r2 for the constructor value x = A[N - 1] with 2
   interval fields. S is the case at the fields, a square. The faces are
   as in fold_square, over a stuck elim of x (CLOS_FOLD_FACE). */
static const Value *elim_square(Machine *m, uint32_t family, const Value *const *a, uint32_t n, const Value *s) {
  const Value *x = a[n - 1u];
  const Value *stuck = stuck_elim(m, family, a, n);
  const Value *r1 = x->args[x->argc - 2u];
  const Value *outer[2];
  const Value *inner[2];
  int side;
  for (side = 0; side < 2; side++) {
    outer[side] = kan_closure4(m, VAL_PLAM, CLOS_FOLD_FACE, family, 3u, x, val_iend(m, side), stuck, NULL);
    inner[side] = elim_at(m, family, a, n, ctor_at2(m, x, r1, val_iend(m, side)));
    if (outer[side] == NULL || inner[side] == NULL)
      return NULL;
  }
  return path_apply(m, path_apply(m, s, r1, outer[0], outer[1]), x->args[x->argc - 1u], inner[0], inner[1]);
}

/* elim P c1 .. cn x over the domain family FAMILY. The case
   of the constructor of x takes each field, then for a recursive field its
   elim, and for a path field the elim along it (CLOS_FOLD_PATH). A path
   constructor and a squash go to elim_path and elim_square. A neutral x
   and a formal hcomp stay neutral. */
static const Value *elim_family(Machine *m, uint32_t family, const Value *const *a, uint32_t n) {
  const Value *x = a[n - 1u];
  const FamilyInfo *fam;
  const CtorInfo *ctor;
  const FieldInfo *f;
  const Value *acc;
  const Value *out;
  uint32_t p;
  uint32_t i;
  if (x == NULL)
    return NULL;
  if (blocked(m, x, OP_ELIM, n - 2u, family + 1u, a, n, &out))
    return out;
  if (val_is(x, OP_HCOMP))
    return stuck_elim(m, family, a, n);
  if (family >= m->family_count || !val_is(x, OP_CTOR) || x->inst >= m->ctor_count)
    return internal(m, "an elim of a value that is not in the family");
  fam = &m->families[family];
  ctor = &m->ctors[x->inst];
  p = fam->param_count;
  if (ctor->family != family || x->inst < fam->first_ctor || x->inst - fam->first_ctor >= n - 2u || x->argc != p + ctor->field_count + ctor->interval_count)
    return internal(m, "an elim of a constructor of another family");
  if (ctor->interval_count > 2u)
    return internal(m, "an elim of a constructor with more than 2 interval fields");
  if (!enter(m))
    return NULL;
  acc = a[1u + (x->inst - fam->first_ctor)];
  for (i = 0; i < ctor->field_count && acc != NULL; i++) {
    f = &ctor->fields[i];
    acc = apply_value(m, acc, x->args[p + i]);
    if (f->recursive && acc != NULL)
      acc = apply_value(m, acc, elim_at(m, family, a, n, x->args[p + i]));
    if (f->fun && acc != NULL)
      acc = apply_value(m, acc, elim_fun_field(m, family, a, n, f, x->args[p + i]));
    if (f->path && acc != NULL)
      acc = apply_value(m, acc, kan_closure4(m, VAL_PLAM, CLOS_FOLD_PATH, family, 4u, x->args[p + i], x->args[p + f->ends[0]], x->args[p + f->ends[1]], stuck_elim(m, family, a, n)));
  }
  if (ctor->interval_count == 1u && acc != NULL)
    acc = elim_path(m, family, a, n, acc);
  if (ctor->interval_count == 2u && acc != NULL)
    acc = elim_square(m, family, a, n, acc);
  m->depth--;
  return acc;
}

/* 1 when the step result R ends the list. *TAIL is then the end. */
static int unfold_end(Machine *m, const Value *g, uint64_t left, const Value *seed, const Value *r, const Value **tail) {
  const Value *p = val_is(r, OP_SOME) ? r->args[0] : r;
  if (val_is(r, OP_NONE)) {
    *tail = constant(m, OP_NIL);
    return 1;
  }
  switch (scrut_of(p)) {
  case SCRUT_NEUTRAL:
    *tail = make(m, VAL_STUCK, OP_UNFOLD, 0, 3, g, val_nat(m, left), seed);
    return 1;
  case SCRUT_VALUE:
    break;
  }
  if (val_is(p, OP_PAIR))
    return 0;
  *tail = internal(m, "an unfold step that is not an Option of a pair");
  return 1;
}

/* unfold g limit seed: at most LIMIT elements. */
static const Value *reduce_unfold(Machine *m, const Value *const *a, uint32_t n) {
  const Value *seed = a[2];
  const Value *out;
  const Value *r;
  const Value *tail = NULL;
  ValBuf items;
  uint64_t i;
  if (blocked(m, a[1], OP_UNFOLD, 0, 0, a, n, &out))
    return out;
  if (a[1]->kind != VAL_NAT)
    return internal(m, "an unfold limit that is not a Nat");
  buf_init(&items);
  for (i = 0; i < a[1]->nat; i++) {
    r = spend(m, 1) ? apply_value(m, a[0], seed) : NULL;
    if (r == NULL)
      return NULL;
    if (unfold_end(m, a[0], a[1]->nat - i, seed, r, &tail))
      return build_list(m, items.items, items.count, tail);
    if (!buf_push(m, &items, r->args[0]->args[0]))
      return NULL;
    seed = r->args[0]->args[1];
  }
  return build_list(m, items.items, items.count, constant(m, OP_NIL));
}

/* A filter test holds: flagYes (kit) or true (a guest Bool test, S4 B2). */
static int filter_keeps(const Value *test) {
  return val_is(test, OP_FLAG_YES) || val_is(test, OP_BOOL_TRUE);
}

static const Value *filter_option(Machine *m, const Value *const *a, uint32_t n) {
  const Value *test;
  const Value *out;
  if (!val_is(a[1], OP_SOME))
    return a[1];
  test = apply_value(m, a[0], a[1]->args[0]);
  if (test == NULL)
    return NULL;
  if (blocked(m, test, OP_FILTER, CARRIER_OPTION, 0, a, n, &out))
    return out;
  return filter_keeps(test) ? a[1] : constant(m, OP_NONE);
}

static const Value *filter_list(Machine *m, const Value *const *a) {
  const Value *test;
  Spine s;
  ValBuf kept;
  uint32_t i;
  if (!spine_of(m, a[1], &s))
    return NULL;
  buf_init(&kept);
  for (i = 0; i < s.count; i++) {
    test = apply_value(m, a[0], s.cells[i]->args[0]);
    if (test == NULL)
      return NULL;
    switch (scrut_of(test)) {
    case SCRUT_NEUTRAL:
      return build_list(m, kept.items, kept.count, make(m, VAL_STUCK, OP_FILTER, CARRIER_LIST, 2, a[0], s.cells[i], NULL));
    case SCRUT_VALUE:
      break;
    }
    if (filter_keeps(test) && !buf_push(m, &kept, s.cells[i]->args[0]))
      return NULL;
  }
  return build_list(m, kept.items, kept.count, list_tail(m, s.tail, OP_FILTER, CARRIER_LIST, a[0]));
}

static const Value *reduce_filter(Machine *m, uint32_t inst, const Value *const *a, uint32_t n) {
  const Value *out;
  if (blocked(m, a[1], OP_FILTER, inst, 0, a, n, &out))
    return out;
  switch ((Carrier)inst) {
  case CARRIER_OPTION:
    return filter_option(m, a, n);
  case CARRIER_LIST:
    return filter_list(m, a);
  case CARRIER_SUM:
    break;
  }
  return internal(m, "a filter with no instance");
}

/* 1 when both arguments are numbers. Else *OUT is the stuck operation. */
static int nat_args(Machine *m, Op op, const Value *const *a, uint32_t n, uint64_t *x, uint64_t *y, const Value **out) {
  if (blocked(m, a[0], op, 0, 0, a, n, out) || blocked(m, a[1], op, 0, 0, a, n, out))
    return 0;
  if (a[0]->kind != VAL_NAT || a[1]->kind != VAL_NAT) {
    *out = internal(m, "a Nat operation on a value that is not a Nat");
    return 0;
  }
  *x = a[0]->nat;
  *y = a[1]->nat;
  return 1;
}

/* 1 when x + y (ADD) or x * y is at most 2^64 - 1. The product test is a
   divide under a non-zero test: the tcc host has no 128-bit type. */
static int nat_fits(int add, uint64_t x, uint64_t y) {
  return add ? x + y >= x : x == 0 || y <= UINT64_MAX / x;
}

/* natAdd a b w and natMul a b w (notary S2, Q-S2-6 (b)): the Nat result. w
   is the evidence that the result fits, so an open w stays stuck. The
   checker gives the closed value fits only when the result fits. */
static const Value *nat_arith(Machine *m, Op op, const Value *const *a, uint32_t n) {
  const Value *out;
  uint64_t x = 0;
  uint64_t y = 0;
  if (!nat_args(m, op, a, n, &x, &y, &out) || blocked(m, a[2], op, 0, 0, a, n, &out))
    return out;
  if (!val_is(a[2], OP_FITS) || !nat_fits(op == OP_NAT_ADD, x, y))
    return internal(m, "a natAdd or natMul with evidence that does not hold");
  return val_nat(m, op == OP_NAT_ADD ? x + y : x * y);
}

/* addFits a b and mulFits a b (notary S2): some fits when the result is at
   most 2^64 - 1, else none. */
static const Value *fits_of(Machine *m, Op op, const Value *const *a, uint32_t n) {
  const Value *out;
  uint64_t x = 0;
  uint64_t y = 0;
  if (!nat_args(m, op, a, n, &x, &y, &out))
    return out;
  return nat_fits(op == OP_ADD_FITS_OF, x, y) ? make(m, VAL_OP, OP_SOME, 0, 1, constant(m, OP_FITS), NULL, NULL) : constant(m, OP_NONE);
}

/* len A X: the op count of the FreeMon value
   X = A[1]. fmEta counts 1, fmUnit 0, fmMul the sum of its sides. A path
   constructor counts one end (the laws keep the count): fmAssoc the sum of
   its 3 fields; fmUnitL and fmUnitR the count of their first field.
   An open fmSquash or hcomp with active faces stays stuck: its boundary
   can be a neutral path application whose count is not yet known. An
   hcomp with a false face counts its base. */
static const Value *fm_len(Machine *m, const Value *const *a, uint32_t n);

/* The sum of the counts of the fields FIRST .. FIRST + COUNT - 1 of
   X = A[1]. A neutral count makes the len of X stuck. A sum above 2^64 - 1
   is an internal error: the value needs 2^64 fmEta nodes (S3). */
static const Value *fm_len_sum(Machine *m, const Value *const *a, uint32_t n, uint32_t first, uint32_t count) {
  const Value *x = a[1];
  const Value *part;
  const Value *sub[2];
  uint64_t sum = 0;
  uint32_t i;
  if (first + count > x->argc)
    return internal(m, "a len of a constructor with too few fields");
  if (!enter(m))
    return NULL;
  sub[0] = a[0];
  for (i = 0; i < count; i++) {
    sub[1] = x->args[first + i];
    part = fm_len(m, sub, 2u);
    if (part == NULL || part->kind != VAL_NAT) {
      m->depth--;
      return part == NULL ? part : val_op(m, VAL_STUCK, OP_FM_LEN, 0, 0, a, n);
    }
    if (sum + part->nat < sum) {
      m->depth--;
      return internal(m, "a len above 2^64 - 1");
    }
    sum += part->nat;
  }
  m->depth--;
  return val_nat(m, sum);
}

static const Value *fm_len(Machine *m, const Value *const *a, uint32_t n) {
  const Value *x = a[1];
  const Value *out;
  const char *name;
  uint32_t p;
  if (x == NULL)
    return NULL;
  if (blocked(m, x, OP_FM_LEN, 0, 0, a, n, &out))
    return out;
  if (val_is(x, OP_HCOMP) && x->argc == 4u)
    return ival_is_end(x->args[1], 0) ? fm_len_sum(m, a, n, 3u, 1u) : val_op(m, VAL_STUCK, OP_FM_LEN, 0, 0, a, n);
  if (!val_is(x, OP_CTOR) || x->inst >= m->ctor_count || m->ctors[x->inst].family >= m->family_count)
    return internal(m, "a len of a value that is not a FreeMon constructor");
  name = m->ctors[x->inst].name;
  p = m->families[m->ctors[x->inst].family].param_count;
  if (strcmp(name, "fmEta") == 0)
    return val_nat(m, 1);
  if (strcmp(name, "fmUnit") == 0)
    return val_nat(m, 0);
  if (strcmp(name, "fmMul") == 0)
    return fm_len_sum(m, a, n, p, 2u);
  if (strcmp(name, "fmAssoc") == 0)
    return fm_len_sum(m, a, n, p, 3u);
  if (strcmp(name, "fmUnitL") == 0 || strcmp(name, "fmUnitR") == 0)
    return fm_len_sum(m, a, n, p, 1u);
  if (strcmp(name, "fmSquash") == 0)
    return val_op(m, VAL_STUCK, OP_FM_LEN, 0, 0, a, n);
  return internal(m, "a len of a constructor of another family");
}

static const Value *nat_sub(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  uint64_t x = 0;
  uint64_t y = 0;
  if (!nat_args(m, OP_NAT_SUB, a, n, &x, &y, &out))
    return out;
  return val_nat(m, x < y ? 0 : x - y);
}

/* natDiv and natMod (S2, R14): the floor and the rest. The divisor is a
   NonZero Nat (S3), so it is not 0. */
static const Value *nat_divmod(Machine *m, Op op, const Value *const *a, uint32_t n) {
  const Value *out;
  uint64_t x = 0;
  uint64_t y = 0;
  if (!nat_args(m, op, a, n, &x, &y, &out))
    return out;
  if (y == 0)
    return internal(m, "a natDiv or natMod with a 0 divisor");
  return val_nat(m, op == OP_NAT_DIV ? x / y : x % y);
}

/* nonZero x (S3, S4 U2): some x when x is not 0, else none.
   The NonZero value is the base value (Nat or Int). */
static const Value *nonzero_of(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  if (blocked(m, a[0], OP_NONZERO_OF, 0, 0, a, n, &out))
    return out;
  if (a[0]->kind == VAL_NAT)
    return a[0]->nat == 0 ? constant(m, OP_NONE) : make(m, VAL_OP, OP_SOME, 0, 1, a[0], NULL, NULL);
  if (a[0]->kind == VAL_INT)
    return bigint_is_zero(&a[0]->bigint) ? constant(m, OP_NONE) : make(m, VAL_OP, OP_SOME, 0, 1, a[0], NULL, NULL);
  return internal(m, "nonZero on a value that is not a Nat or Int");
}

/* nonZeroValue x (S3): the base value. An open x stays stuck. */
static const Value *nonzero_value(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  if (blocked(m, a[0], OP_NONZERO_VALUE, 0, 0, a, n, &out))
    return out;
  return a[0];
}

/* finAdd n a b: (a + b) mod n, with no overflow. A[0] is n. */
static const Value *fin_add(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  uint64_t k = 0;
  uint64_t x = 0;
  uint64_t y = 0;
  if (!nat_args(m, OP_FIN_ADD, a, n, &k, &x, &out))
    return out;
  if (blocked(m, a[2], OP_FIN_ADD, 0, 0, a, n, &out))
    return out;
  if (a[2]->kind != VAL_NAT)
    return internal(m, "a Fin operation on a value that is not a number");
  y = a[2]->nat;
  if (k == 0)
    return internal(m, "a Fin 0 operation");
  x %= k;
  y %= k;
  return val_nat(m, x >= k - y ? x - (k - y) : x + y);
}

/* finNeg n a: (n - a) mod n. A[0] is n. */
static const Value *fin_neg(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  uint64_t k = 0;
  uint64_t x = 0;
  if (!nat_args(m, OP_FIN_NEG, a, n, &k, &x, &out))
    return out;
  if (k == 0)
    return internal(m, "a Fin 0 operation");
  x %= k;
  return val_nat(m, x == 0 ? 0 : k - x);
}

/* The finAll case term: k, body0, ..., body(n-1). Body j at the literal j;
   a neutral k keeps the full argument list. At a literal, eval_op evals
   only the body of that literal, so a literal seldom gets here. */
static const Value *fin_case(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  if (blocked(m, a[0], OP_FIN_CASE, 0, 0, a, n, &out))
    return out;
  if (a[0]->kind != VAL_NAT || a[0]->nat >= n - 1u)
    return internal(m, "a Fin case on a value out of range");
  return a[a[0]->nat + 1u];
}

static const Value *nat_test(Machine *m, Op op, const Value *const *a, uint32_t n) {
  const Value *out;
  uint64_t x = 0;
  uint64_t y = 0;
  if (!nat_args(m, op, a, n, &x, &y, &out))
    return out;
  return flag(m, op == OP_NAT_EQ ? x == y : x <= y);
}

static const Value *reduce_flag_if(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  if (blocked(m, a[0], OP_FLAG_IF, 0, 0, a, n, &out))
    return out;
  if (val_is(a[0], OP_FLAG_YES))
    return a[1];
  if (val_is(a[0], OP_FLAG_NO))
    return a[2];
  return internal(m, "a flagIf of a value that is not a Flag");
}

static const Value *bool_val(Machine *m, int yes) {
  return constant(m, yes ? OP_BOOL_TRUE : OP_BOOL_FALSE);
}

static const Value *reduce_int_neg(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  if (blocked(m, a[0], OP_INT_NEG, 0, 0, a, n, &out))
    return out;
  if (a[0]->kind != VAL_INT)
    return internal(m, "intNeg of a value that is not an Int");
  return val_int(m, bigint_neg(&a[0]->bigint));
}

static const Value *reduce_int_bin(Machine *m, Op op, const Value *const *a, uint32_t n) {
  const Value *out;
  BigInt res;
  uint64_t cost;
  int ok;
  if (blocked(m, a[0], op, 0, 0, a, n, &out) || blocked(m, a[1], op, 0, 0, a, n, &out))
    return out;
  if (a[0]->kind != VAL_INT || a[1]->kind != VAL_INT)
    return internal(m, "an Int operation on a value that is not an Int");
  cost = op == OP_INT_MUL
    ? ((uint64_t)a[0]->bigint.len * (uint64_t)a[1]->bigint.len) + 1u
    : ((uint64_t)a[0]->bigint.len + (uint64_t)a[1]->bigint.len) + 1u;
  if (!spend(m, cost > EVAL_FUEL_STEPS ? EVAL_FUEL_STEPS : cost))
    return NULL;
  if (op == OP_INT_ADD)
    ok = bigint_add(m->arena, &a[0]->bigint, &a[1]->bigint, &res);
  else if (op == OP_INT_SUB)
    ok = bigint_sub(m->arena, &a[0]->bigint, &a[1]->bigint, &res);
  else
    ok = bigint_mul(m->arena, &a[0]->bigint, &a[1]->bigint, &res);
  return ok ? val_int(m, res) : oom(m);
}

static const Value *reduce_int_cmp(Machine *m, Op op, const Value *const *a, uint32_t n) {
  const Value *out;
  int c;
  if (blocked(m, a[0], op, 0, 0, a, n, &out) || blocked(m, a[1], op, 0, 0, a, n, &out))
    return out;
  if (a[0]->kind != VAL_INT || a[1]->kind != VAL_INT)
    return internal(m, "an Int comparison on a value that is not an Int");
  c = bigint_cmp(&a[0]->bigint, &a[1]->bigint);
  if (op == OP_INT_EQ)
    return bool_val(m, c == 0);
  if (op == OP_INT_LT)
    return bool_val(m, c < 0);
  return bool_val(m, c <= 0);
}

static const Value *reduce_int_divmod(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  BigInt q;
  BigInt r;
  uint64_t cost;
  if (blocked(m, a[0], OP_INT_DIVMOD, 0, 0, a, n, &out) || blocked(m, a[1], OP_INT_DIVMOD, 0, 0, a, n, &out))
    return out;
  if (a[0]->kind != VAL_INT || a[1]->kind != VAL_INT)
    return internal(m, "intDivMod on a value that is not an Int");
  if (bigint_is_zero(&a[1]->bigint))
    return internal(m, "intDivMod with a 0 divisor");
  cost = ((uint64_t)a[0]->bigint.len * (uint64_t)a[1]->bigint.len) + 1u;
  if (!spend(m, cost > EVAL_FUEL_STEPS ? EVAL_FUEL_STEPS : cost))
    return NULL;
  if (!bigint_divmod(m->arena, &a[0]->bigint, &a[1]->bigint, &q, &r))
    return oom(m);
  return make(m, VAL_OP, OP_PAIR, 0, 2, val_int(m, q), val_int(m, r), NULL);
}

static const Value *reduce_nat_to_int(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  BigInt bi;
  if (blocked(m, a[0], OP_NAT_TO_INT, 0, 0, a, n, &out))
    return out;
  if (a[0]->kind != VAL_NAT)
    return internal(m, "natToInt on a value that is not a Nat");
  if (!bigint_from_u64(m->arena, a[0]->nat, &bi))
    return oom(m);
  return val_int(m, bi);
}

static const Value *reduce_int_to_nat(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  uint64_t u = 0u;
  if (blocked(m, a[0], OP_INT_TO_NAT, 0, 0, a, n, &out))
    return out;
  if (a[0]->kind != VAL_INT)
    return internal(m, "intToNat on a value that is not an Int");
  if (!bigint_to_u64(&a[0]->bigint, &u))
    return constant(m, OP_NONE);
  return make(m, VAL_OP, OP_SOME, 0, 1, val_nat(m, u), NULL, NULL);
}

/* The spine of the closed list XS of the op OP (S4 B2). 1 = S holds the
   cells and the list ends in nil. 0 = OUT holds the result: the stuck op
   for a neutral list or a neutral end, or NULL after a refusal. */
static int list_closed(Machine *m, Op op, const Value *xs, const Value *const *a, uint32_t n, Spine *s, const Value **out) {
  *out = NULL;
  if (blocked(m, xs, op, 0, 0, a, n, out) || !spine_of(m, xs, s) || blocked(m, s->tail, op, 0, 0, a, n, out))
    return 0;
  if (val_is(s->tail, OP_NIL))
    return 1;
  *out = internal(m, "a list that does not end in nil");
  return 0;
}

/* S4 B1 Bytes ops and B3 Text ops (U4). Each op is total. Fuel: one step
   for the call and one step for each 16 bytes that the op reads or writes. */
static int spend_bytes(Machine *m, uint64_t len) {
  return spend(m, (len >> 4) + 1u);
}

/* A new buffer of LEN bytes (1 byte when LEN is 0), or NULL after oom. */
static unsigned char *text_buf(Machine *m, size_t len) {
  unsigned char *p = arena_alloc(m->arena, len == 0 ? 1u : len);
  if (p == NULL)
    oom(m);
  return p;
}

/* A length of 0 goes with a NULL pointer: no memcpy and no memcmp then. */
static void bytes_copy(unsigned char *dst, const unsigned char *src, size_t len) {
  if (len != 0)
    memcpy(dst, src, len);
}

/* The bytes of V from the offset POS (POS is not above the length). */
static const unsigned char *bytes_at(const Value *v, size_t pos) {
  return pos == 0 ? v->bytes : v->bytes + pos;
}

/* 1 when one of the N arguments stops the op OP: OUT is the stuck op. */
static int text_blocked(Machine *m, Op op, const Value *const *a, uint32_t n, const Value **out) {
  uint32_t i;
  for (i = 0; i < n; i++)
    if (blocked(m, a[i], op, 0, 0, a, n, out))
      return 1;
  return 0;
}

static const Value *some_val(Machine *m, const Value *x) {
  return x == NULL ? NULL : make(m, VAL_OP, OP_SOME, 0, 1, x, NULL, NULL);
}

/* The fuel of a decimal conversion of LEN digits or limbs: it is
   quadratic, as intDivMod. */
static int spend_square(Machine *m, uint64_t len) {
  uint64_t cost = len > 4096u ? EVAL_FUEL_STEPS : len * len + 1u;
  return spend(m, cost > EVAL_FUEL_STEPS ? EVAL_FUEL_STEPS : cost);
}

/* S4 B10 (U6, Q-S4-1 (a)): SHA-256, hex and base64. */
static const Value *reduce_sha256(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  const Value *raw;
  unsigned char *buf;
  if (text_blocked(m, OP_SHA256, a, n, &out))
    return out;
  if (a[0]->kind != VAL_BYTES)
    return internal(m, "sha256 on a value that is not Bytes");
  if (!spend_bytes(m, a[0]->byte_len))
    return NULL;
  buf = text_buf(m, SHA256_LEN);
  if (buf == NULL)
    return NULL;
  sha256_bytes(a[0]->bytes, a[0]->byte_len, buf);
  raw = val_bytes(m, buf, SHA256_LEN);
  if (raw == NULL)
    return NULL;
  return make(m, VAL_OP, OP_SHA256_OF, 0, 1, raw, NULL, NULL);
}

static const Value *reduce_sha256_to_bytes(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  if (text_blocked(m, OP_SHA256_TO_BYTES, a, n, &out))
    return out;
  if (!val_is(a[0], OP_SHA256_OF) || a[0]->argc != 1u || a[0]->args[0]->kind != VAL_BYTES)
    return internal(m, "sha256ToBytes on a value that is not a Sha256Digest");
  if (!spend(m, 1))
    return NULL;
  return a[0]->args[0];
}

static const Value *reduce_hex_encode(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  size_t out_len;
  unsigned char *buf;
  if (text_blocked(m, OP_HEX_ENCODE, a, n, &out))
    return out;
  if (a[0]->kind != VAL_BYTES)
    return internal(m, "hexEncode on a value that is not Bytes");
  if (!spend_bytes(m, a[0]->byte_len))
    return NULL;
  if (a[0]->byte_len > (~(size_t)0 - 1u) / 2u)
    return oom(m);
  out_len = a[0]->byte_len * 2u;
  buf = text_buf(m, out_len);
  if (buf == NULL)
    return NULL;
  hex_encode(a[0]->bytes, a[0]->byte_len, (char *)buf);
  return val_text(m, buf, out_len);
}

static const Value *reduce_hex_decode(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  size_t out_len;
  unsigned char *buf;
  if (text_blocked(m, OP_HEX_DECODE, a, n, &out))
    return out;
  if (a[0]->kind != VAL_TEXT)
    return internal(m, "hexDecode on a value that is not Text");
  if (!spend_bytes(m, a[0]->byte_len))
    return NULL;
  if (a[0]->byte_len % 2u != 0u)
    return constant(m, OP_NONE);
  out_len = a[0]->byte_len / 2u;
  buf = text_buf(m, out_len);
  if (buf == NULL)
    return NULL;
  if (!hex_decode((const char *)a[0]->bytes, a[0]->byte_len, buf))
    return constant(m, OP_NONE);
  return some_val(m, val_bytes(m, buf, out_len));
}

static const Value *reduce_base64_encode(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  size_t out_len;
  unsigned char *buf;
  if (text_blocked(m, OP_BASE64_ENCODE, a, n, &out))
    return out;
  if (a[0]->kind != VAL_BYTES)
    return internal(m, "base64Encode on a value that is not Bytes");
  if (!spend_bytes(m, a[0]->byte_len))
    return NULL;
  if (a[0]->byte_len > (~(size_t)0 - 2u) / 4u * 3u)
    return oom(m);
  out_len = base64_encoded_len(a[0]->byte_len);
  buf = text_buf(m, out_len);
  if (buf == NULL)
    return NULL;
  base64_encode(a[0]->bytes, a[0]->byte_len, (char *)buf);
  return val_text(m, buf, out_len);
}

static const Value *reduce_base64_decode(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  size_t cap;
  size_t out_len = 0u;
  unsigned char *buf;
  if (text_blocked(m, OP_BASE64_DECODE, a, n, &out))
    return out;
  if (a[0]->kind != VAL_TEXT)
    return internal(m, "base64Decode on a value that is not Text");
  if (!spend_bytes(m, a[0]->byte_len))
    return NULL;
  if (a[0]->byte_len % 4u != 0u)
    return constant(m, OP_NONE);
  cap = (a[0]->byte_len / 4u) * 3u;
  buf = text_buf(m, cap);
  if (buf == NULL)
    return NULL;
  if (!base64_decode((const char *)a[0]->bytes, a[0]->byte_len, buf, &out_len))
    return constant(m, OP_NONE);
  return some_val(m, val_bytes(m, buf, out_len));
}

/* S4 B4 (U5b/U5c, Q-S4-20 (a)): C-core Found/Piece constructors, Piece fold,
   and pattern text functions (10 total ops). */
static const Value *pat_make_found(Machine *m, size_t start, size_t end, const Value *val) {
  return make(m, VAL_OP, OP_FOUND_OF, 0, 3, val_nat(m, (uint64_t)start), val_nat(m, (uint64_t)end), val);
}

static const Value *pat_make_piece_gap(Machine *m, const Value *text, size_t b_lo, size_t b_hi) {
  return make(m, VAL_OP, OP_PIECE_GAP, 0, 1, val_text(m, bytes_at(text, b_lo), b_hi - b_lo), NULL, NULL);
}

static const Value *pat_make_piece_hit(Machine *m, const Value *found_val) {
  return make(m, VAL_OP, OP_PIECE_HIT, 0, 1, found_val, NULL, NULL);
}

static const Value *reduce_fold_piece(Machine *m, const Value *const *a, uint32_t n) {
  const Value *pc = a[2];
  const Value *out;
  if (blocked(m, pc, OP_FOLD_PIECE, 0, 0, a, n, &out))
    return out;
  if (val_is(pc, OP_PIECE_GAP))
    return apply_value(m, a[0], pc->args[0]);
  if (val_is(pc, OP_PIECE_HIT))
    return apply_value(m, a[1], pc->args[0]);
  return internal(m, "a fold of a value that is not a Piece");
}

static const Value *reduce_pat_op(Machine *m, Op op, const Value *const *a, uint32_t n) {
  const Value *pat = a[0];
  int is_replace = op == OP_PAT_REPLACE_ALL || op == OP_PAT_REPLACE_FIRST;
  const Value *text = is_replace ? a[2] : a[1];
  const Value *out = NULL;
  PatCtx ctx;
  int neut;
  int hit = 0;
  size_t start = 0u;
  size_t end = 0u;
  neut = pat_check_neutral(m, pat);
  if (neut < 0)
    return NULL;
  if (neut == 1 || blocked(m, text, op, 0, 0, a, n, &out))
    return out != NULL ? out : val_op(m, VAL_STUCK, op, 0, 0, a, n);
  if (text->kind != VAL_TEXT)
    return internal(m, "a pattern operation on a value that is not a Text");
  if (!pat_ctx_init(&ctx, m, pat, text))
    return NULL;
  if (op == OP_PAT_MATCH_WHOLE) {
    int stuck = 0;
    const Value *val;
    if (!pat_run_whole(&ctx, &hit))
      return NULL;
    if (!hit)
      return constant(m, OP_NONE);
    val = pat_match_value(&ctx, 1, 0u, ctx.cp_len, &stuck);
    if (stuck)
      return val_op(m, VAL_STUCK, op, 0, 0, a, n);
    if (val == NULL)
      return NULL;
    return some_val(m, val);
  }
  if (op == OP_PAT_MATCH_PREFIX) {
    int stuck = 0;
    const Value *val;
    if (!pat_run_prefix(&ctx, &hit, &end))
      return NULL;
    if (!hit)
      return constant(m, OP_NONE);
    val = pat_match_value(&ctx, 0, 0u, end, &stuck);
    if (stuck)
      return val_op(m, VAL_STUCK, op, 0, 0, a, n);
    if (val == NULL)
      return NULL;
    return some_val(m, pat_make_found(m, 0u, end, val));
  }
  if (op == OP_PAT_FIND) {
    int stuck = 0;
    const Value *val;
    if (!pat_run_find_from(&ctx, 0u, &hit, &start, &end))
      return NULL;
    if (!hit)
      return constant(m, OP_NONE);
    val = pat_match_value(&ctx, 0, start, end, &stuck);
    if (stuck)
      return val_op(m, VAL_STUCK, op, 0, 0, a, n);
    if (val == NULL)
      return NULL;
    return some_val(m, pat_make_found(m, start, end, val));
  }
  if (op == OP_PAT_CONTAINS) {
    if (!pat_run_find_from(&ctx, 0u, &hit, &start, &end))
      return NULL;
    return constant(m, hit ? OP_BOOL_TRUE : OP_BOOL_FALSE);
  }
  if (op == OP_PAT_REPLACE_FIRST) {
    const Value *val;
    const Value *rep;
    int stuck = 0;
    size_t pre;
    size_t suf_off;
    size_t suf;
    size_t total;
    unsigned char *buf;
    if (!pat_run_find_from(&ctx, 0u, &hit, &start, &end))
      return NULL;
    if (!hit)
      return text;
    val = pat_match_value(&ctx, 0, start, end, &stuck);
    if (stuck)
      return val_op(m, VAL_STUCK, op, 0, 0, a, n);
    if (val == NULL)
      return NULL;
    rep = apply_value(m, a[1], val);
    if (rep == NULL)
      return NULL;
    if (scrut_of(rep) == SCRUT_NEUTRAL)
      return val_op(m, VAL_STUCK, op, 0, 0, a, n);
    if (rep->kind != VAL_TEXT)
      return internal(m, "patReplaceFirst callback did not return a Text");
    pre = ctx.byte_off[start];
    suf_off = ctx.byte_off[end];
    suf = text->byte_len - suf_off;
    if (rep->byte_len > SIZE_MAX - pre || suf > SIZE_MAX - (pre + rep->byte_len))
      return oom(m);
    total = pre + rep->byte_len + suf;
    if (!spend_bytes(m, total))
      return NULL;
    buf = text_buf(m, total);
    if (buf == NULL)
      return NULL;
    bytes_copy(buf, text->bytes, pre);
    bytes_copy(buf + pre, rep->bytes, rep->byte_len);
    bytes_copy(buf + pre + rep->byte_len, bytes_at(text, suf_off), suf);
    return val_text(m, buf, total);
  }
  if (op == OP_PAT_COUNT) {
    uint64_t count = 0u;
    size_t s = 0u;
    for (;;) {
      if (!spend(m, 1u) || !pat_run_find_from(&ctx, s, &hit, &start, &end))
        return NULL;
      if (!hit)
        break;
      count++;
      if (end > start)
        s = end;
      else if (start == ctx.cp_len)
        break;
      else
        s = start + 1u;
    }
    return val_nat(m, count);
  }
  if (op == OP_PAT_FIND_ALL) {
    ValBuf items;
    size_t s = 0u;
    buf_init(&items);
    for (;;) {
      int stuck = 0;
      const Value *val;
      if (!spend(m, 1u) || !pat_run_find_from(&ctx, s, &hit, &start, &end))
        return NULL;
      if (!hit)
        break;
      val = pat_match_value(&ctx, 0, start, end, &stuck);
      if (stuck)
        return val_op(m, VAL_STUCK, op, 0, 0, a, n);
      if (val == NULL)
        return NULL;
      if (!buf_push(m, &items, pat_make_found(m, start, end, val)))
        return NULL;
      if (end > start)
        s = end;
      else if (start == ctx.cp_len)
        break;
      else
        s = start + 1u;
    }
    return build_list(m, items.items, items.count, constant(m, OP_NIL));
  }
  if (op == OP_PAT_SPLIT) {
    ValBuf items;
    size_t s = 0u;
    size_t gap = 0u;
    buf_init(&items);
    for (;;) {
      if (!spend(m, 1u) || !pat_run_find_from(&ctx, s, &hit, &start, &end))
        return NULL;
      if (!hit)
        break;
      if (!buf_push(m, &items, val_text(m, bytes_at(text, ctx.byte_off[gap]), ctx.byte_off[start] - ctx.byte_off[gap])))
        return NULL;
      gap = end;
      if (end > start)
        s = end;
      else if (start == ctx.cp_len)
        break;
      else
        s = start + 1u;
    }
    if (!buf_push(m, &items, val_text(m, bytes_at(text, ctx.byte_off[gap]), ctx.byte_off[ctx.cp_len] - ctx.byte_off[gap])))
      return NULL;
    return build_list(m, items.items, items.count, constant(m, OP_NIL));
  }
  if (op == OP_PAT_SCAN) {
    ValBuf items;
    size_t s = 0u;
    size_t gap = 0u;
    buf_init(&items);
    for (;;) {
      int stuck = 0;
      const Value *val;
      const Value *fv;
      if (!spend(m, 1u) || !pat_run_find_from(&ctx, s, &hit, &start, &end))
        return NULL;
      if (!hit)
        break;
      val = pat_match_value(&ctx, 0, start, end, &stuck);
      if (stuck)
        return val_op(m, VAL_STUCK, op, 0, 0, a, n);
      if (val == NULL)
        return NULL;
      if (!buf_push(m, &items, pat_make_piece_gap(m, text, ctx.byte_off[gap], ctx.byte_off[start])))
        return NULL;
      fv = pat_make_found(m, start, end, val);
      if (!buf_push(m, &items, pat_make_piece_hit(m, fv)))
        return NULL;
      gap = end;
      if (end > start)
        s = end;
      else if (start == ctx.cp_len)
        break;
      else
        s = start + 1u;
    }
    if (!buf_push(m, &items, pat_make_piece_gap(m, text, ctx.byte_off[gap], ctx.byte_off[ctx.cp_len])))
      return NULL;
    return build_list(m, items.items, items.count, constant(m, OP_NIL));
  }
  if (op == OP_PAT_REPLACE_ALL) {
    ValBuf parts;
    size_t s = 0u;
    size_t gap = 0u;
    size_t total = 0u;
    uint32_t hits = 0u;
    unsigned char *buf;
    size_t pos = 0u;
    uint32_t i;
    buf_init(&parts);
    for (;;) {
      int stuck = 0;
      const Value *gv;
      const Value *val;
      const Value *rep;
      if (!spend(m, 1u) || !pat_run_find_from(&ctx, s, &hit, &start, &end))
        return NULL;
      if (!hit)
        break;
      val = pat_match_value(&ctx, 0, start, end, &stuck);
      if (stuck)
        return val_op(m, VAL_STUCK, op, 0, 0, a, n);
      if (val == NULL)
        return NULL;
      gv = val_text(m, bytes_at(text, ctx.byte_off[gap]), ctx.byte_off[start] - ctx.byte_off[gap]);
      if (!buf_push(m, &parts, gv))
        return NULL;
      if (gv->byte_len > SIZE_MAX - total)
        return oom(m);
      total += gv->byte_len;
      rep = apply_value(m, a[1], val);
      if (rep == NULL)
        return NULL;
      if (scrut_of(rep) == SCRUT_NEUTRAL)
        return val_op(m, VAL_STUCK, op, 0, 0, a, n);
      if (rep->kind != VAL_TEXT)
        return internal(m, "patReplaceAll callback did not return a Text");
      if (!buf_push(m, &parts, rep))
        return NULL;
      if (rep->byte_len > SIZE_MAX - total)
        return oom(m);
      total += rep->byte_len;
      hits++;
      gap = end;
      if (end > start)
        s = end;
      else if (start == ctx.cp_len)
        break;
      else
        s = start + 1u;
    }
    if (hits == 0u)
      return text;
    {
      const Value *tail = val_text(m, bytes_at(text, ctx.byte_off[gap]), ctx.byte_off[ctx.cp_len] - ctx.byte_off[gap]);
      if (!buf_push(m, &parts, tail))
        return NULL;
      if (tail->byte_len > SIZE_MAX - total)
        return oom(m);
      total += tail->byte_len;
    }
    if (!spend_bytes(m, total))
      return NULL;
    buf = text_buf(m, total);
    if (buf == NULL)
      return NULL;
    for (i = 0u; i < parts.count; i++) {
      bytes_copy(buf + pos, parts.items[i]->bytes, parts.items[i]->byte_len);
      pos += parts.items[i]->byte_len;
    }
    return val_text(m, buf, total);
  }
  return internal(m, "an unknown pattern operation");
}

static const Value *reduce_proj(Machine *m, uint32_t inst, uint32_t field, const Value *const *a, uint32_t n) {
  const Value *x = a[0];
  const Value *out;
  uint32_t at;
  if (blocked(m, x, OP_PROJ, inst, field, a, n, &out))
    return out;
  /* A formal hcomp has no fields: the projection is stuck (S4 R3 (a)). */
  if (val_is(x, OP_HCOMP))
    return val_op(m, VAL_STUCK, OP_PROJ, inst, field, a, n);
  if (!val_is(x, OP_CTOR) || x->inst != inst || inst >= m->ctor_count || m->ctors[inst].family >= m->family_count)
    return internal(m, "a projection of a value of the wrong family");
  at = m->families[m->ctors[inst].family].param_count + field;
  return at < x->argc ? x->args[at] : internal(m, "a projection of a missing field");
}

/* S4 B5 (U6, Q-S4-1 (a), Q-S4-7 (a)): strict RFC 8259 JSON ops, sink and
   canonical printer. */
static int is_json_val(const Value *v) {
  return val_is(v, OP_JSON_NULL) || val_is(v, OP_JSON_BOOL) || val_is(v, OP_JSON_INT) ||
         val_is(v, OP_JSON_DEC_OF) || val_is(v, OP_JSON_TEXT) || val_is(v, OP_JSON_ARRAY) ||
         val_is(v, OP_JSON_OBJECT);
}

static const Value *reduce_json_decimal(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  const Value *s = a[0];
  int is_int = 0;
  size_t matched;
  if (text_blocked(m, OP_JSON_DECIMAL, a, n, &out))
    return out;
  if (s->kind != VAL_TEXT)
    return internal(m, "jsonDecimal on a value that is not Text");
  if (!spend_bytes(m, s->byte_len))
    return NULL;
  matched = json_number_scan(s->byte_len == 0u ? "" : (const char *)s->bytes, s->byte_len, &is_int);
  if (matched == 0u || matched != s->byte_len)
    return constant(m, OP_NONE);
  if (is_int) {
    BigInt bi;
    int no_mem = 0;
    if (!spend_square(m, s->byte_len / 9u + 1u))
      return NULL;
    if (!bigint_parse_dec(m->arena, (const char *)s->bytes, s->byte_len, &bi, &no_mem))
      return no_mem ? oom(m) : internal(m, "jsonDecimal integer parse failed");
    return some_val(m, make(m, VAL_OP, OP_JSON_INT, 0, 1, val_int(m, bi), NULL, NULL));
  }
  return some_val(m, make(m, VAL_OP, OP_JSON_DEC_OF, 0, 1, s, NULL, NULL));
}

static const Value *reduce_json_accessor(Machine *m, Op op, const Value *const *a, uint32_t n) {
  const Value *v = a[0];
  const Value *out;
  if (blocked(m, v, op, 0, 0, a, n, &out))
    return out;
  if (!is_json_val(v))
    return internal(m, "a Json accessor on a value that is not Json");
  if (!spend(m, 1))
    return NULL;
  if (op == OP_JSON_IS_NULL)
    return bool_val(m, val_is(v, OP_JSON_NULL));
  if (op == OP_JSON_AS_BOOL)
    return val_is(v, OP_JSON_BOOL) ? some_val(m, v->args[0]) : constant(m, OP_NONE);
  if (op == OP_JSON_AS_INT)
    return val_is(v, OP_JSON_INT) ? some_val(m, v->args[0]) : constant(m, OP_NONE);
  if (op == OP_JSON_AS_DECIMAL)
    return val_is(v, OP_JSON_DEC_OF) ? some_val(m, v->args[0]) : constant(m, OP_NONE);
  if (op == OP_JSON_AS_TEXT)
    return val_is(v, OP_JSON_TEXT) ? some_val(m, v->args[0]) : constant(m, OP_NONE);
  if (op == OP_JSON_AS_ARRAY)
    return val_is(v, OP_JSON_ARRAY) ? some_val(m, v->args[0]) : constant(m, OP_NONE);
  if (op == OP_JSON_AS_OBJECT)
    return val_is(v, OP_JSON_OBJECT) ? some_val(m, v->args[0]) : constant(m, OP_NONE);
  return internal(m, "an unknown Json accessor");
}

static const Value *reduce_json_field(Machine *m, const Value *const *a, uint32_t n) {
  const Value *v = a[0];
  const Value *map;
  const Value *out;
  uint32_t pos = 0u;
  int found = 0;
  if (text_blocked(m, OP_JSON_FIELD, a, n, &out))
    return out;
  if (!is_json_val(v))
    return internal(m, "jsonField on a value that is not Json");
  if (a[1]->kind != VAL_TEXT)
    return internal(m, "jsonField with a key that is not Text");
  if (!val_is(v, OP_JSON_OBJECT)) {
    if (!spend(m, 1))
      return NULL;
    return constant(m, OP_NONE);
  }
  map = v->args[0];
  if (blocked(m, map, OP_JSON_FIELD, 0, 0, a, n, &out))
    return out;
  if (!val_is(map, OP_GMAP_OF) || map->argc % 2u != 0u)
    return internal(m, "jsonField on an object that is not a Map");
  if (!spend(m, 1))
    return NULL;
  if (!ev_gmap_find(map, a[1], &pos, &found))
    return internal(m, "jsonField with an invalid key");
  return found ? some_val(m, map->args[pos * 2u + 1u]) : constant(m, OP_NONE);
}

static const Value *reduce_json_index(Machine *m, const Value *const *a, uint32_t n) {
  const Value *v = a[0];
  const Value *xs;
  const Value *out;
  uint64_t i;
  if (text_blocked(m, OP_JSON_INDEX, a, n, &out))
    return out;
  if (!is_json_val(v))
    return internal(m, "jsonIndex on a value that is not Json");
  if (a[1]->kind != VAL_NAT)
    return internal(m, "jsonIndex with an index that is not Nat");
  if (!spend(m, 1))
    return NULL;
  if (!val_is(v, OP_JSON_ARRAY))
    return constant(m, OP_NONE);
  xs = v->args[0];
  if (blocked(m, xs, OP_JSON_INDEX, 0, 0, a, n, &out))
    return out;
  for (i = a[1]->nat; i > 0u && val_is(xs, OP_CONS); i--) {
    if (!spend(m, 1))
      return NULL;
    xs = xs->args[1];
  }
  if (val_is(xs, OP_CONS))
    return some_val(m, xs->args[0]);
  if (blocked(m, xs, OP_JSON_INDEX, 0, 0, a, n, &out))
    return out;
  return val_is(xs, OP_NIL) ? constant(m, OP_NONE) : internal(m, "jsonIndex on a list that does not end in nil");
}

typedef struct {
  Machine *m;
  int failed;
  int sentinel;
} JsonSinkCtx;

typedef struct JsonItem {
  const Value *val;
  struct JsonItem *prev;
} JsonItem;

typedef struct {
  JsonItem *last;
} JsonArr;

typedef struct {
  const Value **items;
  uint32_t *htab;
  uint32_t count;
  uint32_t cap;
  uint32_t hcap;
} JsonObj;

static const Value *jsink_copy_text(JsonSinkCtx *c, const char *utf8, size_t len) {
  unsigned char *buf = text_buf(c->m, len);
  const Value *v;
  if (buf == NULL) {
    c->failed = 1;
    return NULL;
  }
  bytes_copy(buf, (const unsigned char *)utf8, len);
  v = val_text(c->m, buf, len);
  if (v == NULL)
    c->failed = 1;
  return v;
}

static void *jsink_null(void *vp) {
  JsonSinkCtx *c = vp;
  const Value *v;
  if (c->failed || !spend(c->m, 1)) {
    c->failed = 1;
    return NULL;
  }
  v = constant(c->m, OP_JSON_NULL);
  if (v == NULL)
    c->failed = 1;
  return (void *)v;
}

static void *jsink_bool(void *vp, int b) {
  JsonSinkCtx *c = vp;
  const Value *v;
  if (c->failed || !spend(c->m, 1)) {
    c->failed = 1;
    return NULL;
  }
  v = make(c->m, VAL_OP, OP_JSON_BOOL, 0, 1, bool_val(c->m, b), NULL, NULL);
  if (v == NULL)
    c->failed = 1;
  return (void *)v;
}

static void *jsink_int(void *vp, const char *digits, size_t len) {
  JsonSinkCtx *c = vp;
  BigInt bi;
  int no_mem = 0;
  const Value *v;
  if (c->failed || !spend_square(c->m, len / 9u + 1u)) {
    c->failed = 1;
    return NULL;
  }
  if (!bigint_parse_dec(c->m->arena, digits, len, &bi, &no_mem)) {
    if (no_mem)
      oom(c->m);
    else
      internal(c->m, "json integer parse failed");
    c->failed = 1;
    return NULL;
  }
  v = make(c->m, VAL_OP, OP_JSON_INT, 0, 1, val_int(c->m, bi), NULL, NULL);
  if (v == NULL)
    c->failed = 1;
  return (void *)v;
}

static void *jsink_decimal(void *vp, const char *text, size_t len) {
  JsonSinkCtx *c = vp;
  const Value *s;
  const Value *v;
  if (c->failed || !spend_bytes(c->m, len)) {
    c->failed = 1;
    return NULL;
  }
  s = jsink_copy_text(c, text, len);
  if (s == NULL)
    return NULL;
  v = make(c->m, VAL_OP, OP_JSON_DEC_OF, 0, 1, s, NULL, NULL);
  if (v == NULL)
    c->failed = 1;
  return (void *)v;
}

static void *jsink_text(void *vp, const char *utf8, size_t len) {
  JsonSinkCtx *c = vp;
  const Value *s;
  const Value *v;
  if (c->failed || !spend_bytes(c->m, len)) {
    c->failed = 1;
    return NULL;
  }
  s = jsink_copy_text(c, utf8, len);
  if (s == NULL)
    return NULL;
  v = make(c->m, VAL_OP, OP_JSON_TEXT, 0, 1, s, NULL, NULL);
  if (v == NULL)
    c->failed = 1;
  return (void *)v;
}

static void *jsink_array_new(void *vp) {
  JsonSinkCtx *c = vp;
  JsonArr *arr;
  if (c->failed || !spend(c->m, 1)) {
    c->failed = 1;
    return &c->sentinel;
  }
  arr = arena_alloc(c->m->arena, sizeof *arr);
  if (arr == NULL) {
    oom(c->m);
    c->failed = 1;
    return &c->sentinel;
  }
  arr->last = NULL;
  return arr;
}

static void *jsink_array_push(void *vp, void *arrp, void *item) {
  JsonSinkCtx *c = vp;
  JsonArr *arr = arrp;
  JsonItem *node;
  if (c->failed || arrp == &c->sentinel || !spend(c->m, 1)) {
    c->failed = 1;
    return &c->sentinel;
  }
  node = arena_alloc(c->m->arena, sizeof *node);
  if (node == NULL) {
    oom(c->m);
    c->failed = 1;
    return &c->sentinel;
  }
  node->val = (const Value *)item;
  node->prev = arr->last;
  arr->last = node;
  return arr;
}

static void *jsink_array_end(void *vp, void *arrp) {
  JsonSinkCtx *c = vp;
  JsonArr *arr = arrp;
  JsonItem *cur;
  const Value *xs;
  const Value *v;
  if (c->failed || arrp == &c->sentinel) {
    c->failed = 1;
    return NULL;
  }
  xs = constant(c->m, OP_NIL);
  if (xs == NULL) {
    c->failed = 1;
    return NULL;
  }
  for (cur = arr->last; cur != NULL; cur = cur->prev) {
    if (!spend(c->m, 1)) {
      c->failed = 1;
      return NULL;
    }
    xs = make(c->m, VAL_OP, OP_CONS, 0, 2, cur->val, xs, NULL);
    if (xs == NULL) {
      c->failed = 1;
      return NULL;
    }
  }
  v = make(c->m, VAL_OP, OP_JSON_ARRAY, 0, 1, xs, NULL, NULL);
  if (v == NULL)
    c->failed = 1;
  return (void *)v;
}

static uint32_t jsink_key_hash(const Value *key) {
  uint32_t h = 2166136261u;
  size_t i;
  for (i = 0u; i < key->byte_len; i++) {
    h ^= (uint32_t)key->bytes[i];
    h *= 16777619u;
  }
  return h;
}

static int jsink_key_eq(const Value *a, const Value *b) {
  if (a->byte_len != b->byte_len)
    return 0;
  return a->byte_len == 0u || memcmp(a->bytes, b->bytes, a->byte_len) == 0;
}

static int jsink_obj_has(JsonSinkCtx *c, const JsonObj *o, const Value *key) {
  uint32_t mask;
  uint32_t slot;
  if (o->hcap == 0u)
    return 0;
  mask = o->hcap - 1u;
  slot = jsink_key_hash(key) & mask;
  for (;;) {
    uint32_t entry;
    if (!spend(c->m, 1u)) {
      c->failed = 1;
      return -1;
    }
    entry = o->htab[slot];
    if (entry == 0u)
      return 0;
    if (jsink_key_eq(o->items[(entry - 1u) * 2u], key))
      return 1;
    slot = (slot + 1u) & mask;
  }
}

static int jsink_obj_rehash(JsonSinkCtx *c, JsonObj *o, uint32_t new_hcap) {
  uint32_t *ht;
  uint32_t mask = new_hcap - 1u;
  uint32_t i;
  if (!spend(c->m, (uint64_t)new_hcap)) {
    c->failed = 1;
    return 0;
  }
  ht = arena_alloc(c->m->arena, (size_t)new_hcap * sizeof *ht);
  if (ht == NULL) {
    oom(c->m);
    c->failed = 1;
    return 0;
  }
  memset(ht, 0, (size_t)new_hcap * sizeof *ht);
  for (i = 0u; i < o->count; i++) {
    uint32_t slot = jsink_key_hash(o->items[i * 2u]) & mask;
    while (ht[slot] != 0u) {
      if (!spend(c->m, 1u)) {
        c->failed = 1;
        return 0;
      }
      slot = (slot + 1u) & mask;
    }
    ht[slot] = i + 1u;
  }
  o->htab = ht;
  o->hcap = new_hcap;
  return 1;
}

static int jsink_obj_sort(JsonSinkCtx *c, JsonObj *o) {
  const Value **src;
  const Value **dst;
  const Value **tmp;
  uint32_t n = o->count;
  uint32_t width;
  if (n <= 1u)
    return 1;
  tmp = arena_alloc(c->m->arena, (size_t)n * 2u * sizeof *tmp);
  if (tmp == NULL) {
    oom(c->m);
    c->failed = 1;
    return 0;
  }
  src = o->items;
  dst = tmp;
  for (width = 1u; width < n; width <<= 1u) {
    uint32_t left;
    if (!spend(c->m, (uint64_t)n)) {
      c->failed = 1;
      return 0;
    }
    for (left = 0u; left < n; ) {
      uint32_t mid = (n - left > width) ? left + width : n;
      uint32_t end = (n - mid > width) ? mid + width : n;
      uint32_t i = left;
      uint32_t j = mid;
      uint32_t k = left;
      while (i < mid && j < end) {
        int ord = 0;
        ev_gmap_cmp(src[i * 2u], src[j * 2u], &ord);
        if (ord <= 0) {
          dst[k * 2u] = src[i * 2u];
          dst[k * 2u + 1u] = src[i * 2u + 1u];
          i++;
        } else {
          dst[k * 2u] = src[j * 2u];
          dst[k * 2u + 1u] = src[j * 2u + 1u];
          j++;
        }
        k++;
      }
      while (i < mid) {
        dst[k * 2u] = src[i * 2u];
        dst[k * 2u + 1u] = src[i * 2u + 1u];
        i++;
        k++;
      }
      while (j < end) {
        dst[k * 2u] = src[j * 2u];
        dst[k * 2u + 1u] = src[j * 2u + 1u];
        j++;
        k++;
      }
      left = end;
    }
    {
      const Value **swap = src;
      src = dst;
      dst = swap;
    }
    if (width > UINT32_MAX / 2u)
      break;
  }
  o->items = src;
  return 1;
}

static void *jsink_object_new(void *vp) {
  JsonSinkCtx *c = vp;
  JsonObj *o;
  if (c->failed || !spend(c->m, 1)) {
    c->failed = 1;
    return &c->sentinel;
  }
  o = arena_alloc(c->m->arena, sizeof *o);
  if (o == NULL) {
    oom(c->m);
    c->failed = 1;
    return &c->sentinel;
  }
  o->items = NULL;
  o->htab = NULL;
  o->count = 0u;
  o->cap = 0u;
  o->hcap = 0u;
  return o;
}

static void *jsink_object_key(void *vp, void *objp, const char *utf8, size_t len, int *dup) {
  JsonSinkCtx *c = vp;
  JsonObj *o = objp;
  const Value *k;
  int has;
  *dup = 0;
  if (c->failed || objp == &c->sentinel || !spend_bytes(c->m, len)) {
    c->failed = 1;
    return &c->sentinel;
  }
  k = jsink_copy_text(c, utf8, len);
  if (k == NULL)
    return &c->sentinel;
  has = jsink_obj_has(c, o, k);
  if (has < 0)
    return &c->sentinel;
  if (has)
    *dup = 1;
  return (void *)k;
}

static void *jsink_object_put(void *vp, void *objp, void *keyp, void *item) {
  JsonSinkCtx *c = vp;
  JsonObj *o = objp;
  const Value *k = keyp;
  uint32_t mask;
  uint32_t slot;
  if (c->failed || objp == &c->sentinel || keyp == &c->sentinel) {
    c->failed = 1;
    return &c->sentinel;
  }
  if (!spend(c->m, 1u)) {
    c->failed = 1;
    return &c->sentinel;
  }
  if (o->count == o->cap) {
    uint32_t new_cap = o->cap == 0u ? 8u : o->cap * 2u;
    const Value **fresh;
    if (new_cap <= o->cap || new_cap > UINT32_MAX / 2u) {
      oom(c->m);
      c->failed = 1;
      return &c->sentinel;
    }
    if (o->count > 0u && !spend(c->m, (uint64_t)o->count)) {
      c->failed = 1;
      return &c->sentinel;
    }
    fresh = arena_alloc(c->m->arena, (size_t)new_cap * 2u * sizeof *fresh);
    if (fresh == NULL) {
      oom(c->m);
      c->failed = 1;
      return &c->sentinel;
    }
    if (o->count > 0u)
      memcpy(fresh, o->items, (size_t)o->count * 2u * sizeof *fresh);
    o->items = fresh;
    o->cap = new_cap;
  }
  if (o->hcap == 0u || (o->count + 1u) > o->hcap / 2u) {
    uint32_t new_hcap = o->hcap == 0u ? 16u : o->hcap * 2u;
    if (new_hcap <= o->hcap || new_hcap > UINT32_MAX / 2u) {
      oom(c->m);
      c->failed = 1;
      return &c->sentinel;
    }
    if (!jsink_obj_rehash(c, o, new_hcap))
      return &c->sentinel;
  }
  o->items[o->count * 2u] = k;
  o->items[o->count * 2u + 1u] = (const Value *)item;
  mask = o->hcap - 1u;
  slot = jsink_key_hash(k) & mask;
  while (o->htab[slot] != 0u) {
    if (!spend(c->m, 1u)) {
      c->failed = 1;
      return &c->sentinel;
    }
    slot = (slot + 1u) & mask;
  }
  o->htab[slot] = o->count + 1u;
  o->count++;
  return o;
}

static void *jsink_object_end(void *vp, void *objp) {
  JsonSinkCtx *c = vp;
  JsonObj *o = objp;
  const Value *map;
  const Value *v;
  if (c->failed || objp == &c->sentinel) {
    c->failed = 1;
    return NULL;
  }
  if (!jsink_obj_sort(c, o))
    return NULL;
  map = val_op(c->m, VAL_OP, OP_GMAP_OF, 0, 0, o->items, o->count * 2u);
  if (map == NULL) {
    c->failed = 1;
    return NULL;
  }
  v = make(c->m, VAL_OP, OP_JSON_OBJECT, 0, 1, map, NULL, NULL);
  if (v == NULL)
    c->failed = 1;
  return (void *)v;
}

/* 1 on valid JSON (*VAL_OUT set), 0 on JSON error (*ERR_OUT set), -1 on diag. */
static int json_run_parse(Machine *m, const Value *s, const Value **val_out, JsonError *err_out) {
  JsonSinkCtx ctx;
  JsonSink sink;
  char *scratch;
  void *res;
  if (!spend_bytes(m, s->byte_len))
    return -1;
  scratch = (char *)text_buf(m, s->byte_len);
  if (scratch == NULL)
    return -1;
  ctx.m = m;
  ctx.failed = 0;
  ctx.sentinel = 0;
  sink.ctx = &ctx;
  sink.null_value = jsink_null;
  sink.bool_value = jsink_bool;
  sink.int_value = jsink_int;
  sink.decimal_value = jsink_decimal;
  sink.text_value = jsink_text;
  sink.array_new = jsink_array_new;
  sink.array_push = jsink_array_push;
  sink.array_end = jsink_array_end;
  sink.object_new = jsink_object_new;
  sink.object_key = jsink_object_key;
  sink.object_put = jsink_object_put;
  sink.object_end = jsink_object_end;
  err_out->kind = JSON_ERR_UNEXPECTED;
  err_out->offset = 0u;
  res = json_parse(s->byte_len == 0u ? "" : (const char *)s->bytes, s->byte_len, scratch, &sink, err_out);
  if (ctx.failed)
    return -1;
  if (res == NULL)
    return 0;
  *val_out = (const Value *)res;
  return 1;
}

static size_t utf8_cp_offset(const unsigned char *bytes, size_t byte_off) {
  size_t i;
  size_t cp = 0u;
  for (i = 0u; i < byte_off; i++) {
    if ((bytes[i] & 0xC0u) != 0x80u)
      cp++;
  }
  return cp;
}

static const Value *reduce_json_decode(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  const Value *val = NULL;
  JsonError err;
  int rc;
  if (text_blocked(m, OP_JSON_DECODE, a, n, &out))
    return out;
  if (a[0]->kind != VAL_TEXT)
    return internal(m, "jsonDecode on a value that is not Text");
  rc = json_run_parse(m, a[0], &val, &err);
  if (rc < 0)
    return NULL;
  return rc == 1 ? some_val(m, val) : constant(m, OP_NONE);
}

static const Value *reduce_json_error(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  const Value *val = NULL;
  JsonError err;
  size_t cp_off;
  int rc;
  if (text_blocked(m, OP_JSON_ERROR, a, n, &out))
    return out;
  if (a[0]->kind != VAL_TEXT)
    return internal(m, "jsonError on a value that is not Text");
  rc = json_run_parse(m, a[0], &val, &err);
  if (rc < 0)
    return NULL;
  if (rc == 1)
    return constant(m, OP_NONE);
  cp_off = utf8_cp_offset(a[0]->bytes, err.offset);
  return some_val(m, make(m, VAL_OP, OP_PAIR, 0, 2, val_nat(m, (uint64_t)err.kind), val_nat(m, (uint64_t)cp_off), NULL));
}

typedef struct {
  unsigned char *data;
  size_t len;
  size_t cap;
} JsonBuf;

static int jbuf_reserve(Machine *m, JsonBuf *b, size_t need) {
  size_t total;
  size_t new_cap;
  unsigned char *fresh;
  if (need > ~(size_t)0 - b->len) {
    oom(m);
    return 0;
  }
  total = b->len + need;
  if (total <= b->cap)
    return 1;
  new_cap = b->cap == 0u ? 64u : b->cap;
  while (new_cap < total) {
    if (new_cap > (~(size_t)0) / 2u) {
      new_cap = total;
      break;
    }
    new_cap *= 2u;
  }
  fresh = arena_alloc(m->arena, new_cap);
  if (fresh == NULL) {
    oom(m);
    return 0;
  }
  if (b->len > 0u)
    memcpy(fresh, b->data, b->len);
  b->data = fresh;
  b->cap = new_cap;
  return 1;
}

static int jbuf_putc(Machine *m, JsonBuf *b, char ch) {
  if (!jbuf_reserve(m, b, 1u))
    return 0;
  b->data[b->len++] = (unsigned char)ch;
  return 1;
}

static int jbuf_puts(Machine *m, JsonBuf *b, const char *s, size_t len) {
  if (!jbuf_reserve(m, b, len))
    return 0;
  bytes_copy(b->data + b->len, (const unsigned char *)s, len);
  b->len += len;
  return 1;
}

static int jbuf_put_quoted(Machine *m, JsonBuf *b, const unsigned char *utf8, size_t len) {
  size_t qlen;
  const char *src = len == 0u ? "" : (const char *)utf8;
  if (len > (~(size_t)0 - 2u) / 6u) {
    oom(m);
    return 0;
  }
  qlen = json_quoted_len(src, len);
  if (!jbuf_reserve(m, b, qlen))
    return 0;
  json_quote(src, len, (char *)(b->data + b->len));
  b->len += qlen;
  return 1;
}

static int json_print_val(Machine *m, JsonBuf *b, const Value *v, int *stuck) {
  int ok = 1;
  if (scrut_of(v) == SCRUT_NEUTRAL) {
    *stuck = 1;
    return 0;
  }
  if (!enter(m))
    return 0;
  if (!spend(m, 1)) {
    m->depth--;
    return 0;
  }
  if (val_is(v, OP_JSON_NULL)) {
    ok = jbuf_puts(m, b, "null", 4u);
  } else if (val_is(v, OP_JSON_BOOL)) {
    const Value *arg = v->args[0];
    if (scrut_of(arg) == SCRUT_NEUTRAL) {
      *stuck = 1;
      ok = 0;
    } else if (val_is(arg, OP_BOOL_TRUE)) {
      ok = jbuf_puts(m, b, "true", 4u);
    } else if (val_is(arg, OP_BOOL_FALSE)) {
      ok = jbuf_puts(m, b, "false", 5u);
    } else {
      internal(m, "jsonPrint on a non-Bool payload");
      ok = 0;
    }
  } else if (val_is(v, OP_JSON_INT)) {
    const Value *arg = v->args[0];
    if (scrut_of(arg) == SCRUT_NEUTRAL) {
      *stuck = 1;
      ok = 0;
    } else if (arg->kind != VAL_INT) {
      internal(m, "jsonPrint on a non-Int payload");
      ok = 0;
    } else {
      char *dec = NULL;
      size_t dlen = 0u;
      if (!spend_square(m, arg->bigint.len)) {
        ok = 0;
      } else if (!bigint_to_dec(m->arena, &arg->bigint, &dec, &dlen)) {
        oom(m);
        ok = 0;
      } else {
        ok = jbuf_puts(m, b, dec, dlen);
      }
    }
  } else if (val_is(v, OP_JSON_DEC_OF)) {
    const Value *arg = v->args[0];
    if (scrut_of(arg) == SCRUT_NEUTRAL) {
      *stuck = 1;
      ok = 0;
    } else if (arg->kind != VAL_TEXT) {
      internal(m, "jsonPrint on a non-Text decimal payload");
      ok = 0;
    } else if (!spend_bytes(m, arg->byte_len)) {
      ok = 0;
    } else {
      ok = jbuf_puts(m, b, arg->byte_len == 0u ? "" : (const char *)arg->bytes, arg->byte_len);
    }
  } else if (val_is(v, OP_JSON_TEXT)) {
    const Value *arg = v->args[0];
    if (scrut_of(arg) == SCRUT_NEUTRAL) {
      *stuck = 1;
      ok = 0;
    } else if (arg->kind != VAL_TEXT) {
      internal(m, "jsonPrint on a non-Text payload");
      ok = 0;
    } else if (!spend_bytes(m, arg->byte_len)) {
      ok = 0;
    } else {
      ok = jbuf_put_quoted(m, b, arg->bytes, arg->byte_len);
    }
  } else if (val_is(v, OP_JSON_ARRAY)) {
    const Value *xs = v->args[0];
    int first = 1;
    ok = jbuf_putc(m, b, '[');
    while (ok) {
      if (scrut_of(xs) == SCRUT_NEUTRAL) {
        *stuck = 1;
        ok = 0;
        break;
      }
      if (val_is(xs, OP_NIL))
        break;
      if (!val_is(xs, OP_CONS)) {
        internal(m, "jsonPrint on an array that is not a List");
        ok = 0;
        break;
      }
      if (!spend(m, 1)) {
        ok = 0;
        break;
      }
      if (!first && !jbuf_putc(m, b, ',')) {
        ok = 0;
        break;
      }
      first = 0;
      if (!json_print_val(m, b, xs->args[0], stuck)) {
        ok = 0;
        break;
      }
      xs = xs->args[1];
    }
    if (ok)
      ok = jbuf_putc(m, b, ']');
  } else if (val_is(v, OP_JSON_OBJECT)) {
    const Value *map = v->args[0];
    if (scrut_of(map) == SCRUT_NEUTRAL) {
      *stuck = 1;
      ok = 0;
    } else if (!val_is(map, OP_GMAP_OF) || map->argc % 2u != 0u) {
      internal(m, "jsonPrint on an object that is not a Map");
      ok = 0;
    } else {
      uint32_t i;
      ok = jbuf_putc(m, b, '{');
      for (i = 0u; i < map->argc && ok; i += 2u) {
        const Value *key = map->args[i];
        const Value *val = map->args[i + 1u];
        if (scrut_of(key) == SCRUT_NEUTRAL) {
          *stuck = 1;
          ok = 0;
          break;
        }
        if (key->kind != VAL_TEXT) {
          internal(m, "jsonPrint on an object key that is not Text");
          ok = 0;
          break;
        }
        if (!spend_bytes(m, key->byte_len)) {
          ok = 0;
          break;
        }
        if (i > 0u && !jbuf_putc(m, b, ',')) {
          ok = 0;
          break;
        }
        if (!jbuf_put_quoted(m, b, key->bytes, key->byte_len) || !jbuf_putc(m, b, ':')) {
          ok = 0;
          break;
        }
        if (!json_print_val(m, b, val, stuck)) {
          ok = 0;
          break;
        }
      }
      if (ok)
        ok = jbuf_putc(m, b, '}');
    }
  } else {
    internal(m, "jsonPrint on a value that is not Json");
    ok = 0;
  }
  m->depth--;
  return ok;
}

static const Value *reduce_json_print(Machine *m, const Value *const *a, uint32_t n) {
  JsonBuf buf;
  int stuck = 0;
  buf.data = NULL;
  buf.len = 0u;
  buf.cap = 0u;
  if (!json_print_val(m, &buf, a[0], &stuck))
    return stuck ? val_op(m, VAL_STUCK, OP_JSON_PRINT, 0, 0, a, n) : NULL;
  return val_text(m, buf.data, buf.len);
}

/* S5 U4 (Q-S5-3 (a)): pure ops on FsPath, ExitCode, UtcTime, Instant, Duration. */
static const Value *reduce_fs_path_make(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  if (text_blocked(m, OP_FS_PATH_MAKE, a, n, &out))
    return out;
  if (a[0]->kind != VAL_BYTES)
    return internal(m, "fsPath on a value that is not Bytes");
  if (!spend_bytes(m, a[0]->byte_len))
    return NULL;
  if (!script_fs_path_valid(a[0]->bytes, a[0]->byte_len))
    return constant(m, OP_NONE);
  return some_val(m, make(m, VAL_OP, OP_FS_PATH_OF, 0, 1, a[0], NULL, NULL));
}

static const Value *reduce_fs_path_bytes(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  if (text_blocked(m, OP_FS_PATH_BYTES, a, n, &out))
    return out;
  if (!val_is(a[0], OP_FS_PATH_OF) || a[0]->argc != 1u || a[0]->args[0]->kind != VAL_BYTES)
    return internal(m, "fsPathBytes on a value that is not an FsPath");
  if (!spend(m, 1))
    return NULL;
  return a[0]->args[0];
}

static const Value *reduce_utc_time_micros(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  if (text_blocked(m, OP_UTC_TIME_MICROS, a, n, &out))
    return out;
  if (!val_is(a[0], OP_UTC_TIME_OF) || a[0]->argc != 1u || a[0]->args[0]->kind != VAL_NAT)
    return internal(m, "utcTimeMicros on a value that is not a UtcTime");
  if (!spend(m, 1))
    return NULL;
  return a[0]->args[0];
}

static const Value *reduce_utc_time_of_micros(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  if (text_blocked(m, OP_UTC_TIME_OF_MICROS, a, n, &out))
    return out;
  if (a[0]->kind != VAL_NAT)
    return internal(m, "utcTimeOfMicros on a value that is not Nat");
  if (!spend(m, 1))
    return NULL;
  if (a[0]->nat > UTC_TIME_MAX_MICROS)
    return constant(m, OP_NONE);
  return some_val(m, make(m, VAL_OP, OP_UTC_TIME_OF, 0, 1, a[0], NULL, NULL));
}

static const Value *reduce_format_iso8601(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  char tmp[ISO8601_FMT_MAX];
  size_t len;
  unsigned char *buf;
  if (text_blocked(m, OP_FORMAT_ISO8601, a, n, &out))
    return out;
  if (!val_is(a[0], OP_UTC_TIME_OF) || a[0]->argc != 1u || a[0]->args[0]->kind != VAL_NAT)
    return internal(m, "formatIso8601 on a value that is not a UtcTime");
  if (!spend(m, 1))
    return NULL;
  len = script_format_iso8601(a[0]->args[0]->nat, tmp);
  buf = text_buf(m, len);
  if (buf == NULL)
    return NULL;
  memcpy(buf, tmp, len);
  return val_text(m, buf, len);
}

static const Value *reduce_iso8601_parse(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  uint64_t micros = 0u;
  uint32_t rc;
  if (text_blocked(m, OP_ISO8601_PARSE, a, n, &out))
    return out;
  if (a[0]->kind != VAL_TEXT)
    return internal(m, "iso8601Parse on a value that is not Text");
  if (!spend_bytes(m, a[0]->byte_len))
    return NULL;
  rc = script_parse_iso8601(a[0]->bytes, a[0]->byte_len, &micros);
  if (rc != ISO8601_OK)
    return make(m, VAL_OP, OP_INL, 0, 1, val_nat(m, rc), NULL, NULL);
  return make(m, VAL_OP, OP_INR, 0, 1,
              make(m, VAL_OP, OP_UTC_TIME_OF, 0, 1, val_nat(m, micros), NULL, NULL),
              NULL, NULL);
}

static const Value *reduce_instant_since(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  uint64_t later;
  uint64_t earlier;
  if (text_blocked(m, OP_INSTANT_SINCE, a, n, &out))
    return out;
  if (!val_is(a[0], OP_INSTANT_OF) || a[0]->argc != 1u || a[0]->args[0]->kind != VAL_NAT ||
      !val_is(a[1], OP_INSTANT_OF) || a[1]->argc != 1u || a[1]->args[0]->kind != VAL_NAT)
    return internal(m, "instantSince on values that are not Instant");
  if (!spend(m, 1))
    return NULL;
  later = a[0]->args[0]->nat;
  earlier = a[1]->args[0]->nat;
  return make(m, VAL_OP, OP_DURATION_OF, 0, 1, val_nat(m, later > earlier ? later - earlier : 0u), NULL, NULL);
}

static const Value *reduce_duration_of_nanos(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  if (text_blocked(m, OP_DURATION_OF_NANOS, a, n, &out))
    return out;
  if (a[0]->kind != VAL_NAT)
    return internal(m, "durationOfNanos on a value that is not Nat");
  if (!spend(m, 1))
    return NULL;
  return make(m, VAL_OP, OP_DURATION_OF, 0, 1, a[0], NULL, NULL);
}

static const Value *reduce_duration_nanos(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  if (text_blocked(m, OP_DURATION_NANOS, a, n, &out))
    return out;
  if (!val_is(a[0], OP_DURATION_OF) || a[0]->argc != 1u || a[0]->args[0]->kind != VAL_NAT)
    return internal(m, "durationNanos on a value that is not Duration");
  if (!spend(m, 1))
    return NULL;
  return a[0]->args[0];
}

static const Value *reduce_exit_code_clamp(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  uint64_t code;
  if (text_blocked(m, OP_EXIT_CODE_CLAMP, a, n, &out))
    return out;
  if (a[0]->kind != VAL_NAT)
    return internal(m, "exitCodeClamp on a value that is not Nat");
  if (!spend(m, 1))
    return NULL;
  code = a[0]->nat > 255u ? 255u : a[0]->nat;
  return make(m, VAL_OP, OP_EXIT_CODE_OF, 0, 1, val_nat(m, code), NULL, NULL);
}

static const Value *reduce_exit_code_nat(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  if (text_blocked(m, OP_EXIT_CODE_NAT, a, n, &out))
    return out;
  if (!val_is(a[0], OP_EXIT_CODE_OF) || a[0]->argc != 1u || a[0]->args[0]->kind != VAL_NAT)
    return internal(m, "exitCodeNat on a value that is not ExitCode");
  if (!spend(m, 1))
    return NULL;
  return a[0]->args[0];
}

/* S5 U5: pure ops on FsPath (join, parent, name, ext), glob match, and FsStat. */
static const Value *reduce_fs_path_join(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  const Value *p0;
  const Value *p1;
  unsigned char tmp[FS_PATH_MAX_BYTES];
  size_t len = 0u;
  unsigned char *buf;
  if (text_blocked(m, OP_FS_PATH_JOIN, a, n, &out))
    return out;
  if (!val_is(a[0], OP_FS_PATH_OF) || a[0]->argc != 1u || a[0]->args[0]->kind != VAL_BYTES ||
      !val_is(a[1], OP_FS_PATH_OF) || a[1]->argc != 1u || a[1]->args[0]->kind != VAL_BYTES)
    return internal(m, "fsPathJoin on values that are not FsPath");
  p0 = a[0]->args[0];
  p1 = a[1]->args[0];
  if (!spend_bytes(m, p0->byte_len + p1->byte_len))
    return NULL;
  if (!script_fs_path_join(p0->bytes, p0->byte_len, p1->bytes, p1->byte_len, tmp, &len))
    return constant(m, OP_NONE);
  buf = text_buf(m, len);
  if (buf == NULL)
    return NULL;
  memcpy(buf, tmp, len);
  return some_val(m, make(m, VAL_OP, OP_FS_PATH_OF, 0, 1, val_bytes(m, buf, len), NULL, NULL));
}

static const Value *reduce_fs_path_parent(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  const Value *p0;
  unsigned char tmp[FS_PATH_MAX_BYTES];
  size_t len;
  unsigned char *buf;
  if (text_blocked(m, OP_FS_PATH_PARENT, a, n, &out))
    return out;
  if (!val_is(a[0], OP_FS_PATH_OF) || a[0]->argc != 1u || a[0]->args[0]->kind != VAL_BYTES)
    return internal(m, "fsPathParent on a value that is not FsPath");
  p0 = a[0]->args[0];
  if (!spend_bytes(m, p0->byte_len))
    return NULL;
  len = script_fs_path_parent(p0->bytes, p0->byte_len, tmp);
  buf = text_buf(m, len);
  if (buf == NULL)
    return NULL;
  memcpy(buf, tmp, len);
  return make(m, VAL_OP, OP_FS_PATH_OF, 0, 1, val_bytes(m, buf, len), NULL, NULL);
}

static const Value *reduce_fs_path_name(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  const Value *p0;
  size_t off = 0u;
  size_t len = 0u;
  if (text_blocked(m, OP_FS_PATH_NAME, a, n, &out))
    return out;
  if (!val_is(a[0], OP_FS_PATH_OF) || a[0]->argc != 1u || a[0]->args[0]->kind != VAL_BYTES)
    return internal(m, "fsPathName on a value that is not FsPath");
  p0 = a[0]->args[0];
  if (!spend_bytes(m, p0->byte_len))
    return NULL;
  script_fs_path_name(p0->bytes, p0->byte_len, &off, &len);
  return val_bytes(m, len == 0u ? NULL : p0->bytes + off, len);
}

static const Value *reduce_fs_path_ext(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  const Value *p0;
  size_t off = 0u;
  size_t len = 0u;
  if (text_blocked(m, OP_FS_PATH_EXT, a, n, &out))
    return out;
  if (!val_is(a[0], OP_FS_PATH_OF) || a[0]->argc != 1u || a[0]->args[0]->kind != VAL_BYTES)
    return internal(m, "fsPathExt on a value that is not FsPath");
  p0 = a[0]->args[0];
  if (!spend_bytes(m, p0->byte_len))
    return NULL;
  script_fs_path_ext(p0->bytes, p0->byte_len, &off, &len);
  return val_bytes(m, len == 0u ? NULL : p0->bytes + off, len);
}

static const Value *reduce_fs_glob_match(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  if (text_blocked(m, OP_FS_GLOB_MATCH, a, n, &out))
    return out;
  if (a[0]->kind != VAL_BYTES || a[1]->kind != VAL_BYTES)
    return internal(m, "fsGlobMatch on values that are not Bytes");
  if (!spend_bytes(m, a[0]->byte_len + a[1]->byte_len))
    return NULL;
  return bool_val(m, script_fs_glob_match(a[0]->bytes, a[0]->byte_len, a[1]->bytes, a[1]->byte_len));
}

static const Value *reduce_fs_stat_field(Machine *m, Op op, unsigned idx, const Value *const *a, uint32_t n) {
  const Value *out;
  uint64_t val;
  if (text_blocked(m, op, a, n, &out))
    return out;
  if (!val_is(a[0], OP_FS_STAT_OF) || a[0]->argc != 1u || a[0]->args[0]->kind != VAL_BYTES ||
      a[0]->args[0]->byte_len != FS_STAT_BYTES)
    return internal(m, "fsStat accessor on a value that is not FsStat");
  if (!spend(m, 1))
    return NULL;
  val = script_fs_stat_field(a[0]->args[0]->bytes, idx);
  if (op == OP_FS_STAT_MODIFIED) {
    if (val > UTC_TIME_MAX_MICROS)
      val = UTC_TIME_MAX_MICROS;
    return make(m, VAL_OP, OP_UTC_TIME_OF, 0, 1, val_nat(m, val), NULL, NULL);
  }
  if (op == OP_FS_STAT_MODE)
    val &= 07777ULL;
  return val_nat(m, val);
}

/* S5 U6: pure ops on CmdSpec (cmdSpec, cmdWithCwd, cmdWithEnv, cmdClearEnv). */
static const Value *reduce_cmd_spec_make(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  Spine sp;
  ScriptBytes small[64];
  ScriptBytes *items;
  size_t bytes_cost = 0u;
  size_t len = 0u;
  unsigned char *buf;
  uint32_t i;
  uint64_t timeout;
  uint64_t stdout_cap;
  uint64_t stderr_cap;
  if (text_blocked(m, OP_CMD_SPEC_MAKE, a, n, &out))
    return out;
  if (!list_closed(m, OP_CMD_SPEC_MAKE, a[0], a, n, &sp, &out))
    return out;
  for (i = 0u; i < sp.count; i++) {
    const Value *item = sp.cells[i]->args[0];
    if (blocked(m, item, OP_CMD_SPEC_MAKE, 0, 0, a, n, &out))
      return out;
    if (item->kind != VAL_BYTES)
      return internal(m, "cmdSpec with an argv item that is not Bytes");
    if (bytes_cost <= CMD_SPEC_MAX_BYTES) {
      size_t add = item->byte_len > CMD_SPEC_MAX_BYTES ? CMD_SPEC_MAX_BYTES + 1u : item->byte_len;
      bytes_cost += add;
    }
  }
  if (!val_is(a[1], OP_DURATION_OF) || a[1]->argc != 1u || a[1]->args[0]->kind != VAL_NAT ||
      a[2]->kind != VAL_NAT || a[3]->kind != VAL_NAT)
    return internal(m, "cmdSpec on values of wrong type");
  if (!spend(m, (uint64_t)sp.count + 1u) ||
      !spend_bytes(m, bytes_cost > CMD_SPEC_MAX_BYTES ? CMD_SPEC_MAX_BYTES : bytes_cost))
    return NULL;
  timeout = a[1]->args[0]->nat;
  stdout_cap = a[2]->nat;
  stderr_cap = a[3]->nat;
  if (sp.count == 0u || timeout == 0ULL || sp.count > (CMD_SPEC_MAX_BYTES - 34u) / 4u)
    return constant(m, OP_NONE);
  if (sp.count <= 64u) {
    items = small;
  } else {
    items = arena_alloc(m->arena, (size_t)sp.count * sizeof *items);
    if (items == NULL)
      return oom(m);
  }
  for (i = 0u; i < sp.count; i++) {
    const Value *item = sp.cells[i]->args[0];
    items[i].ptr = item->bytes;
    items[i].len = item->byte_len;
  }
  if (!script_cmd_spec_make(items, sp.count, timeout, stdout_cap, stderr_cap, NULL, 0u, &len))
    return constant(m, OP_NONE);
  buf = text_buf(m, len);
  if (buf == NULL)
    return NULL;
  if (!script_cmd_spec_make(items, sp.count, timeout, stdout_cap, stderr_cap, buf, len, &len))
    return internal(m, "cmdSpec encode failed");
  return some_val(m, make(m, VAL_OP, OP_CMD_SPEC_OF, 0, 1, val_bytes(m, buf, len), NULL, NULL));
}

static const Value *reduce_cmd_with_cwd(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  const Value *p0;
  const Value *s0;
  size_t len = 0u;
  unsigned char *buf;
  if (text_blocked(m, OP_CMD_WITH_CWD, a, n, &out))
    return out;
  if (!val_is(a[0], OP_FS_PATH_OF) || a[0]->argc != 1u || a[0]->args[0]->kind != VAL_BYTES ||
      !val_is(a[1], OP_CMD_SPEC_OF) || a[1]->argc != 1u || a[1]->args[0]->kind != VAL_BYTES)
    return internal(m, "cmdWithCwd on values of wrong type");
  p0 = a[0]->args[0];
  s0 = a[1]->args[0];
  if (!spend_bytes(m, p0->byte_len + s0->byte_len))
    return NULL;
  if (!script_cmd_spec_with_cwd(s0->bytes, s0->byte_len, p0->bytes, p0->byte_len, NULL, 0u, &len))
    return constant(m, OP_NONE);
  buf = text_buf(m, len);
  if (buf == NULL)
    return NULL;
  if (!script_cmd_spec_with_cwd(s0->bytes, s0->byte_len, p0->bytes, p0->byte_len, buf, len, &len))
    return internal(m, "cmdWithCwd encode failed");
  return some_val(m, make(m, VAL_OP, OP_CMD_SPEC_OF, 0, 1, val_bytes(m, buf, len), NULL, NULL));
}

static const Value *reduce_cmd_with_env(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  const Value *nm;
  const Value *vl;
  const Value *s0;
  size_t ncost;
  size_t vcost;
  size_t len = 0u;
  unsigned char *buf;
  if (text_blocked(m, OP_CMD_WITH_ENV, a, n, &out))
    return out;
  if (a[0]->kind != VAL_BYTES || a[1]->kind != VAL_BYTES ||
      !val_is(a[2], OP_CMD_SPEC_OF) || a[2]->argc != 1u || a[2]->args[0]->kind != VAL_BYTES)
    return internal(m, "cmdWithEnv on values of wrong type");
  nm = a[0];
  vl = a[1];
  s0 = a[2]->args[0];
  ncost = nm->byte_len > CMD_SPEC_MAX_BYTES ? CMD_SPEC_MAX_BYTES : nm->byte_len;
  vcost = vl->byte_len > CMD_SPEC_MAX_BYTES ? CMD_SPEC_MAX_BYTES : vl->byte_len;
  if (!spend_bytes(m, s0->byte_len + ncost + vcost))
    return NULL;
  if (!script_cmd_spec_with_env(s0->bytes, s0->byte_len, nm->bytes, nm->byte_len,
                                vl->bytes, vl->byte_len, NULL, 0u, &len))
    return constant(m, OP_NONE);
  buf = text_buf(m, len);
  if (buf == NULL)
    return NULL;
  if (!script_cmd_spec_with_env(s0->bytes, s0->byte_len, nm->bytes, nm->byte_len,
                                vl->bytes, vl->byte_len, buf, len, &len))
    return internal(m, "cmdWithEnv encode failed");
  return some_val(m, make(m, VAL_OP, OP_CMD_SPEC_OF, 0, 1, val_bytes(m, buf, len), NULL, NULL));
}

static const Value *reduce_cmd_clear_env(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  const Value *s0;
  size_t len = 0u;
  unsigned char *buf;
  if (text_blocked(m, OP_CMD_CLEAR_ENV, a, n, &out))
    return out;
  if (!val_is(a[0], OP_CMD_SPEC_OF) || a[0]->argc != 1u || a[0]->args[0]->kind != VAL_BYTES)
    return internal(m, "cmdClearEnv on a value that is not CmdSpec");
  s0 = a[0]->args[0];
  if (!spend_bytes(m, s0->byte_len))
    return NULL;
  if (!script_cmd_spec_clear_env(s0->bytes, s0->byte_len, NULL, 0u, &len))
    return internal(m, "cmdClearEnv on invalid CmdSpec");
  buf = text_buf(m, len);
  if (buf == NULL)
    return NULL;
  if (!script_cmd_spec_clear_env(s0->bytes, s0->byte_len, buf, len, &len))
    return internal(m, "cmdClearEnv encode failed");
  return make(m, VAL_OP, OP_CMD_SPEC_OF, 0, 1, val_bytes(m, buf, len), NULL, NULL);
}

/* S5 U8: pure ops on HttpReq and HttpResp (httpReq, httpWithHeader,
   httpRespStatus, httpRespHeader, httpRespBody). */
static const Value *reduce_http_req_make(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  size_t mcost;
  size_t ucost;
  size_t len = 0u;
  unsigned char *buf;
  uint64_t timeout;
  uint64_t cap;
  if (text_blocked(m, OP_HTTP_REQ_MAKE, a, n, &out))
    return out;
  if (a[0]->kind != VAL_BYTES || a[1]->kind != VAL_BYTES ||
      !val_is(a[2], OP_DURATION_OF) || a[2]->argc != 1u || a[2]->args[0]->kind != VAL_NAT ||
      a[3]->kind != VAL_NAT)
    return internal(m, "httpReq on values of wrong type");
  mcost = a[0]->byte_len > HTTP_METHOD_MAX_BYTES ? HTTP_METHOD_MAX_BYTES : a[0]->byte_len;
  ucost = a[1]->byte_len > HTTP_URL_MAX_BYTES ? HTTP_URL_MAX_BYTES : a[1]->byte_len;
  if (!spend_bytes(m, mcost + ucost))
    return NULL;
  timeout = a[2]->args[0]->nat;
  cap = a[3]->nat;
  if (!script_http_req_make(a[0]->bytes, a[0]->byte_len, a[1]->bytes, a[1]->byte_len,
                            timeout, cap, NULL, 0u, &len))
    return constant(m, OP_NONE);
  buf = text_buf(m, len);
  if (buf == NULL)
    return NULL;
  if (!script_http_req_make(a[0]->bytes, a[0]->byte_len, a[1]->bytes, a[1]->byte_len,
                            timeout, cap, buf, len, &len))
    return internal(m, "httpReq encode failed");
  return some_val(m, make(m, VAL_OP, OP_HTTP_REQ_OF, 0, 1, val_bytes(m, buf, len), NULL, NULL));
}

static const Value *reduce_http_with_header(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  const Value *r0;
  size_t ncost;
  size_t vcost;
  size_t len = 0u;
  unsigned char *buf;
  if (text_blocked(m, OP_HTTP_WITH_HEADER, a, n, &out))
    return out;
  if (a[0]->kind != VAL_BYTES || a[1]->kind != VAL_BYTES ||
      !val_is(a[2], OP_HTTP_REQ_OF) || a[2]->argc != 1u || a[2]->args[0]->kind != VAL_BYTES)
    return internal(m, "httpWithHeader on values of wrong type");
  r0 = a[2]->args[0];
  ncost = a[0]->byte_len > HTTP_REQ_MAX_BYTES ? HTTP_REQ_MAX_BYTES : a[0]->byte_len;
  vcost = a[1]->byte_len > HTTP_REQ_MAX_BYTES ? HTTP_REQ_MAX_BYTES : a[1]->byte_len;
  if (!spend_bytes(m, ncost + vcost + r0->byte_len))
    return NULL;
  if (!script_http_req_with_header(r0->bytes, r0->byte_len,
                                   a[0]->bytes, a[0]->byte_len,
                                   a[1]->bytes, a[1]->byte_len,
                                   NULL, 0u, &len))
    return constant(m, OP_NONE);
  buf = text_buf(m, len);
  if (buf == NULL)
    return NULL;
  if (!script_http_req_with_header(r0->bytes, r0->byte_len,
                                   a[0]->bytes, a[0]->byte_len,
                                   a[1]->bytes, a[1]->byte_len,
                                   buf, len, &len))
    return internal(m, "httpWithHeader encode failed");
  return some_val(m, make(m, VAL_OP, OP_HTTP_REQ_OF, 0, 1, val_bytes(m, buf, len), NULL, NULL));
}

static const Value *reduce_http_resp_status(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  const Value *r0;
  ScriptHttpRespView v;
  if (text_blocked(m, OP_HTTP_RESP_STATUS, a, n, &out))
    return out;
  if (!val_is(a[0], OP_HTTP_RESP_OF) || a[0]->argc != 1u)
    return internal(m, "httpRespStatus on a value that is not HttpResp");
  r0 = a[0]->args[0];
  if (blocked(m, r0, OP_HTTP_RESP_STATUS, 0, 0, a, n, &out))
    return out;
  if (r0->kind != VAL_BYTES)
    return internal(m, "httpRespStatus on a value that is not HttpResp");
  if (!script_http_resp_parse(r0->bytes, r0->byte_len, &v))
    return internal(m, "httpRespStatus on invalid HttpResp bytes");
  if (!spend_bytes(m, v.head_len))
    return NULL;
  return val_nat(m, (uint64_t)v.status);
}

static const Value *reduce_http_resp_header(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  const Value *r0;
  ScriptHttpRespView v;
  ScriptBytes hv;
  if (text_blocked(m, OP_HTTP_RESP_HEADER, a, n, &out))
    return out;
  if (a[0]->kind != VAL_BYTES || !val_is(a[1], OP_HTTP_RESP_OF) || a[1]->argc != 1u)
    return internal(m, "httpRespHeader on values of wrong type");
  r0 = a[1]->args[0];
  if (blocked(m, r0, OP_HTTP_RESP_HEADER, 0, 0, a, n, &out))
    return out;
  if (r0->kind != VAL_BYTES)
    return internal(m, "httpRespHeader on values of wrong type");
  if (!script_http_resp_parse(r0->bytes, r0->byte_len, &v))
    return internal(m, "httpRespHeader on invalid HttpResp bytes");
  if (!spend_bytes(m, v.head_len + a[0]->byte_len))
    return NULL;
  if (!script_http_resp_header(r0->bytes, r0->byte_len,
                               a[0]->bytes, a[0]->byte_len, &hv))
    return constant(m, OP_NONE);
  return some_val(m, val_bytes(m, hv.len == 0u ? NULL : hv.ptr, hv.len));
}

static const Value *reduce_http_resp_body(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  const Value *r0;
  ScriptHttpRespView v;
  size_t body_len;
  if (text_blocked(m, OP_HTTP_RESP_BODY, a, n, &out))
    return out;
  if (!val_is(a[0], OP_HTTP_RESP_OF) || a[0]->argc != 1u)
    return internal(m, "httpRespBody on a value that is not HttpResp");
  r0 = a[0]->args[0];
  if (blocked(m, r0, OP_HTTP_RESP_BODY, 0, 0, a, n, &out))
    return out;
  if (r0->kind != VAL_BYTES)
    return internal(m, "httpRespBody on a value that is not HttpResp");
  if (!script_http_resp_parse(r0->bytes, r0->byte_len, &v))
    return internal(m, "httpRespBody on invalid HttpResp bytes");
  if (!spend_bytes(m, v.head_len))
    return NULL;
  body_len = r0->byte_len - v.head_len;
  return val_bytes(m, body_len == 0u ? NULL : r0->bytes + v.head_len, body_len);
}

static const Value *reduce_trust_pem_parse(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  size_t len = 0u;
  unsigned char *buf;
  int rc;
  if (text_blocked(m, OP_TRUST_PEM_PARSE, a, n, &out))
    return out;
  if (a[0]->kind != VAL_BYTES)
    return internal(m, "trustPemParse on a value that is not Bytes");
  if (!spend_bytes(m, a[0]->byte_len))
    return NULL;
  rc = script_trust_parse_pem(a[0]->bytes, a[0]->byte_len, NULL, 0u, &len);
  if (rc == TRUST_ERR_EMPTY || rc == TRUST_ERR_TOO_MANY)
    return make(m, VAL_OP, OP_INL, 0, 1, val_nat(m, (uint64_t)rc), NULL, NULL);
  if (rc != TRUST_OK)
    return internal(m, "trustPemParse failed");
  buf = text_buf(m, len);
  if (buf == NULL)
    return NULL;
  rc = script_trust_parse_pem(a[0]->bytes, a[0]->byte_len, buf, len, &len);
  if (rc != TRUST_OK)
    return internal(m, "trustPemParse encode failed");
  return make(m, VAL_OP, OP_INR, 0, 1,
              make(m, VAL_OP, OP_TRUST_ANCHORS_OF, 0, 1, val_bytes(m, buf, len), NULL, NULL),
              NULL, NULL);
}

static const Value *reduce_trust_anchors_count(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  const Value *r0;
  uint32_t count = 0u;
  if (text_blocked(m, OP_TRUST_ANCHORS_COUNT, a, n, &out))
    return out;
  if (!val_is(a[0], OP_TRUST_ANCHORS_OF) || a[0]->argc != 1u)
    return internal(m, "trustAnchorsCount on a value that is not TrustAnchors");
  r0 = a[0]->args[0];
  if (blocked(m, r0, OP_TRUST_ANCHORS_COUNT, 0, 0, a, n, &out))
    return out;
  if (r0->kind != VAL_BYTES)
    return internal(m, "trustAnchorsCount on a value that is not TrustAnchors");
  if (!spend(m, 1))
    return NULL;
  if (!script_trust_count(r0->bytes, r0->byte_len, &count))
    return internal(m, "trustAnchorsCount on invalid TrustAnchors bytes");
  return val_nat(m, (uint64_t)count);
}

static uint32_t varied_arity(const Machine *m, Op op, uint32_t inst) {
  const CtorInfo *c = inst < m->ctor_count ? &m->ctors[inst] : NULL;
  const FamilyInfo *f = inst < m->family_count ? &m->families[inst] : NULL;
  if (op == OP_CTOR && c != NULL && c->family < m->family_count)
    return m->families[c->family].param_count + c->field_count + c->interval_count;
  if (op == OP_FAMILY && f != NULL)
    return f->param_count + f->index_count;
  if (op == OP_FOLD_FAMILY && f != NULL)
    return block_ctors(m, f) + (f->block_count > 1u ? f->block_count : 0u) + 2u;
  if (op == OP_ELIM)
    return inst + 2u;
  return UINT32_MAX;
}

static int arity_ok(const Machine *m, Op op, uint32_t inst, uint32_t n) {
  if ((size_t)op >= sizeof OP_ARITY)
    return 0;
  if (op == OP_KMAP_OF || op == OP_GMAP_OF)
    return n % 2u == 0u;
  if (op == OP_SYSTEM)
    return n % 2u == 0u;
  if (op == OP_FIN_CASE)
    return n >= 2u;
  if (OP_ARITY[op] != VARIES)
    return n == (uint32_t)OP_ARITY[op];
  return n == varied_arity(m, op, inst);
}

/* The Kan operations (S2, R11 (a)). A line L is a path value in U, and
   L(r) is L at the interval value r. A Kan rule gives a value at once; a
   rule that needs a function of an interval value gives a closure tag. */

#define KAN_FRESH_BASE 0x20000000u
#define KAN_FRESH_MASK 0x0fffffffu
#define TRANSP_CONV_BASE 0x30000000u

static const Value *line_at(Machine *m, const Value *line, const Value *r) {
  return path_apply(m, line, r, NULL, NULL);
}

/* L at a fresh interval variable, never at i0: a neutral line can be a
   type former at i0. Eval has no level, so the Machine gives a level above
   each context level. A Kan rule reads only the head kind. */
static const Value *fresh_ivar(Machine *m) {
  uint32_t level = KAN_FRESH_BASE + (m->fresh & KAN_FRESH_MASK);
  m->fresh++;
  return val_ivar(m, level);
}

static const Value *line_head(Machine *m, const Value *line) {
  return line_at(m, line, fresh_ivar(m));
}

/* T when it is a KIND value (the former of a line at each point), else an
   internal error. */
static const Value *line_former(Machine *m, const Value *t, ValKind kind) {
  if (t == NULL || t->kind == kind)
    return t;
  return internal(m, "a line that changes its type former");
}

static const Value *kan_closure4(Machine *m, ValKind kind, ClosTag tag, uint32_t field, uint32_t argc, const Value *x, const Value *y, const Value *z, const Value *w) {
  const Value **args;
  Value *v;
  if (x == NULL || (argc > 1u && y == NULL) || (argc > 2u && z == NULL) || (argc > 3u && w == NULL))
    return NULL;
  args = arena_alloc(m->arena, 4u * sizeof *args);
  if (args == NULL)
    return oom(m);
  v = new_value(m, kind);
  if (v == NULL)
    return NULL;
  args[0] = x;
  args[1] = y;
  args[2] = z;
  args[3] = w;
  v->name = kind == VAL_PLAM ? "i" : "x";
  v->tag = tag;
  v->field = field;
  v->args = args;
  v->argc = argc;
  return v;
}

static const Value *kan_closure(Machine *m, ValKind kind, ClosTag tag, uint32_t field, uint32_t argc, const Value *x, const Value *y, const Value *z) {
  return kan_closure4(m, kind, tag, field, argc, x, y, z, NULL);
}

/* The direction of a transport: FORWARD from L(i0) to L(i1), BACK from
   L(i1) to L(i0). A closure of the Pi and Sigma rules holds it in FIELD. */
typedef enum { KAN_FORWARD, KAN_BACK } KanDir;

static const Value *transport(Machine *m, KanDir d, const Value *line, const Value *phi, const Value *base);
static const Value *transp(Machine *m, const Value *line, const Value *phi, const Value *base);
static const Value *hcomp(Machine *m, const Value *ty, const Value *phi, const Value *sys, const Value *base);
static const Value *hcomp_stuck(Machine *m, const Value *ty, const Value *phi, const Value *sys, const Value *base);
static const Value *comp_turn(Machine *m, const Value *tube, const Value *line, const Value *r);
static const Value *comp_dir(Machine *m, KanDir d, const Value *line, const Value *phi, const Value *sys, const Value *base);
static const Value *comp(Machine *m, const Value *line, const Value *phi, const Value *sys, const Value *base);
static const Value *hfill(Machine *m, const Value *ty, const Value *phi, const Value *sys, const Value *base, const Value *r);
static const Value *sys_map(Machine *m, const Value *sys, ClosTag tag, uint32_t field, uint32_t extra, const Value *x, const Value *y, const Value *z);
static const Value *hcomp_pathp_at(Machine *m, const Value *ty, const Value *phi, const Value *sys, const Value *base, const Value *j);
static const Value *transp_pathp_at(Machine *m, KanDir d, const Value *line, const Value *phi, const Value *base, const Value *r);
static const Value *transp_glue(Machine *m, KanDir d, const Value *line, const Value *psi, const Value *u0);
static const Value *unglue_value(Machine *m, const Value *ty, const Value *g);
static const Value *unglue_line(Machine *m, const Value *ty, const Value *g, const Value *r);
static const Value *hcomp_glue(Machine *m, const Value *ty, const Value *phi, const Value *sys, const Value *base);
static const Value *hcomp_univ(Machine *m, const Value *phi, const Value *sys, const Value *base);
static const Value *domain_def(Machine *m, const char *name);
static const Value *eval_isubst(Machine *m, const Value *v, uint32_t level, const Value *s);
static const Value *on_conj(Machine *m, const Value *v, const IConj *c, int shell);
static const Value *face_part(Machine *m, const Value *phi, uint32_t j);
static const Value *sys_split(Machine *m, const Value *sys);

/* S5 U4 (Q-S5-9 (a)): flat catenable continuation queue for scriptBind.
   A leaf frame is OP_SCRIPT_BIND [A, B, f]. A concat node is OP_CONS [q1, q2].
   Right-rotating the left spine during pop keeps depth O(1) and time amortized O(1). */
static const Value *script_bind_concat(Machine *m, const Value *q1, const Value *q2) {
  if (q1 == NULL)
    return q2;
  if (q2 == NULL)
    return q1;
  return make(m, VAL_OP, OP_CONS, 0, 2, q1, q2, NULL);
}

static const Value *script_bind_wrap(Machine *m, const Value *k, const Value *q, const Value *b_last) {
  if (k == NULL || q == NULL)
    return k;
  if (k->kind == VAL_LAM && k->tag == CLOS_SCRIPT_BIND && k->argc == 3u) {
    q = script_bind_concat(m, k->args[1], q);
    k = k->args[0];
  }
  return kan_closure(m, VAL_LAM, CLOS_SCRIPT_BIND, 0, 3, k, q, b_last);
}

static const Value *script_bind_pop(Machine *m, const Value *q, const Value **out_frame) {
  while (val_is(q, OP_CONS)) {
    if (!spend(m, 1))
      return NULL;
    if (val_is(q->args[0], OP_CONS)) {
      const Value *right = make(m, VAL_OP, OP_CONS, 0, 2, q->args[0]->args[1], q->args[1], NULL);
      q = make(m, VAL_OP, OP_CONS, 0, 2, q->args[0]->args[0], right, NULL);
      if (q == NULL)
        return NULL;
    } else {
      *out_frame = q->args[0];
      return q->args[1];
    }
  }
  *out_frame = q;
  return NULL;
}

static const Value *script_bind_loop(Machine *m, const Value *v, const Value *q, const Value *b_last) {
  while (q != NULL) {
    const Value *frame = NULL;
    const Value *next_q;
    if (v == NULL)
      return NULL;
    if (!spend(m, 1))
      return NULL;
    if (val_is(v, OP_CTOR) && v->inst < m->ctor_count) {
      const CtorInfo *ctor = &m->ctors[v->inst];
      const FamilyInfo *fam = &m->families[ctor->family];
      if (strcmp(fam->name, "Script") == 0 && fam->param_count == 1u) {
        if (strcmp(ctor->name, "scPure") == 0 && v->argc == 2u) {
          next_q = script_bind_pop(m, q, &frame);
          if (frame == NULL)
            return NULL;
          v = apply_value(m, frame->args[2], v->args[1]);
          q = next_q;
          continue;
        }
        if (strcmp(ctor->name, "scExit") == 0 && v->argc == 2u) {
          const Value *args[2];
          args[0] = b_last;
          args[1] = v->args[1];
          return val_ctor(m, v->inst, args, 2u);
        }
        if (ctor->field_count >= 1u && ctor->fields[ctor->field_count - 1u].fun && v->argc >= 2u) {
          const Value **args = arena_alloc(m->arena, ((size_t)v->argc + 1u) * sizeof *args);
          uint32_t i;
          const Value *nk;
          if (args == NULL)
            return oom(m);
          args[0] = b_last;
          for (i = 1u; i + 1u < v->argc; i++)
            args[i] = v->args[i];
          nk = script_bind_wrap(m, v->args[v->argc - 1u], q, b_last);
          if (nk == NULL)
            return NULL;
          args[v->argc - 1u] = nk;
          return val_ctor(m, v->inst, args, v->argc);
        }
      }
    }
    next_q = script_bind_pop(m, q, &frame);
    if (frame == NULL)
      return NULL;
    {
      const Value *st[4];
      st[0] = frame->args[0];
      st[1] = frame->args[1];
      st[2] = v;
      st[3] = frame->args[2];
      v = val_op(m, VAL_STUCK, OP_SCRIPT_BIND, 0, 0, st, 4u);
    }
    q = next_q;
  }
  return v;
}

static const Value *script_bind_apply(Machine *m, const Value *base_k, const Value *q, const Value *b_last, const Value *resp) {
  const Value *v = apply_value(m, base_k, resp);
  return script_bind_loop(m, v, q, b_last);
}

static const Value *reduce_script_bind(Machine *m, const Value *const *a, uint32_t n) {
  const Value *frame_args[3];
  const Value *frame;
  if (n != 4u)
    return internal(m, "scriptBind with wrong arity");
  frame_args[0] = a[0];
  frame_args[1] = a[1];
  frame_args[2] = a[3];
  frame = val_op(m, VAL_OP, OP_SCRIPT_BIND, 0, 0, frame_args, 3u);
  if (frame == NULL)
    return NULL;
  return script_bind_loop(m, a[2], frame, a[1]);
}

/* The part FIELD (0: witness, 1: payload) of the Sigma value U. */
static const Value *sigma_part(Machine *m, const Value *u, uint32_t field) {
  const Value *one[1];
  one[0] = u;
  return u == NULL ? NULL : reduce_part(m, field == 0u ? OP_WITNESS : OP_PAYLOAD, one, 1, OP_PACK, field);
}

static KanDir dir_opp(KanDir d) {
  return d == KAN_FORWARD ? KAN_BACK : KAN_FORWARD;
}

/* The direction in the FIELD of the closure K. */
static KanDir dir_of(const Value *k) {
  return k->field == (uint32_t)KAN_BACK ? KAN_BACK : KAN_FORWARD;
}

/* The end where a transport in direction D starts. */
static const Value *dir_source(Machine *m, KanDir d) {
  return val_iend(m, d == KAN_BACK);
}

/* The direction with the source end END, for a closure whose field is an
   index and that holds its direction as an argument. */
static KanDir dir_from(const Value *end) {
  return ival_is_end(end, 1) ? KAN_BACK : KAN_FORWARD;
}

/* The point S on the line of the fill at R in direction D: r /\ s forward,
   r \/ s back. */
static const Value *fill_point(Machine *m, KanDir d, const Value *r, const Value *s) {
  return d == KAN_FORWARD ? ival_meet(m, r, s) : ival_join(m, r, s);
}

/* The face where the fill at R in direction D is its base: phi, or r at
   the source end. The ival_neg makes a face, not a point of a line. */
static const Value *fill_face(Machine *m, KanDir d, const Value *phi, const Value *r) {
  return ival_join(m, phi, d == KAN_FORWARD ? ival_neg(m, r) : r);
}

/* The line of the fill at R along L in direction D: fun s => L (r /\ s)
   forward, fun s => L (r \/ s) back. */
static const Value *fill_line(Machine *m, KanDir d, const Value *line, const Value *r) {
  return kan_closure(m, VAL_PLAM, d == KAN_FORWARD ? CLOS_LINE_MEET : CLOS_LINE_JOIN, 0, 2, line, r, NULL);
}

static const Value *transp_stuck(Machine *m, KanDir d, const Value *line, const Value *phi, const Value *base) {
  return make(m, VAL_STUCK, d == KAN_FORWARD ? OP_TRANSP : OP_TRANSP_BACK, 0, 3, line, phi, base);
}

static const Value *not_typed(Machine *m) {
  return internal(m, "a transport of a value of the wrong type");
}

/* The transport in direction D along the type argument FIELD of the data
   line L. */
static const Value *transp_part(Machine *m, KanDir d, const Value *line, uint32_t field, const Value *phi, const Value *x) {
  return transport(m, d, kan_closure(m, VAL_PLAM, CLOS_LINE_PART, field, 1, line, NULL, NULL), phi, x);
}

/* The fill at R along the domain A of a Pi line, in direction D: X in A at
   the source end of D, moved to A(r). The domain of a Pi moves in the
   direction opposite to the Pi. */
static const Value *pi_dom_fill(Machine *m, KanDir d, const Value *line, const Value *phi, const Value *x, const Value *r) {
  return transport(m, d, kan_closure(m, VAL_PLAM, CLOS_PI_DOM, d, 2, line, r, NULL), fill_face(m, d, phi, r), x);
}

/* The fill at R along the domain A of a Sigma line, in direction D: U in A
   at the source end of D, moved to A(r). The two parts of a Sigma move in
   the direction of the Sigma. */
static const Value *sigma_dom_fill(Machine *m, KanDir d, const Value *line, const Value *phi, const Value *u, const Value *r) {
  return transport(m, d, kan_closure(m, VAL_PLAM, CLOS_SIGMA_DOM, d, 2, line, r, NULL), fill_face(m, d, phi, r), u);
}

/* The type of the point field FIELD of the constructor INST at the
   parameters of the family value T and the values EARLIER of the fields
   before it (S4 items 11 and 13). The field type is over the parameters
   and the earlier fields: the field before it is index 0. */
static const Value *field_type_at(Machine *m, uint32_t inst, uint32_t field, const Value *t, const Value *const *earlier) {
  const Env *env = NULL;
  uint32_t i;
  if (t == NULL)
    return NULL;
  if (!val_is(t, OP_FAMILY) || inst >= m->ctor_count || t->inst != m->ctors[inst].family || field >= m->ctors[inst].field_count)
    return internal(m, "a line that changes its type former");
  for (i = 0; i < t->argc + field; i++) {
    env = env_push(m, env, i < t->argc ? t->args[i] : earlier[i - t->argc]);
    if (env == NULL)
      return NULL;
  }
  return eval_core(m, env, m->ctors[inst].fields[field].type);
}

/* The line of the point field FIELD of the constructor value V under the
   transport in direction D along L at phi: L itself for a recursive field.
   The closure field is FIELD, so the source end of D is an argument. */
static const Value *field_line(Machine *m, KanDir d, const Value *line, const Value *phi, const Value *v, uint32_t field) {
  return m->ctors[v->inst].fields[field].recursive ? line : kan_closure4(m, VAL_PLAM, CLOS_FAMILY_FIELD, field, 4, line, v, phi, dir_source(m, d));
}

/* The type at R of the point field FIELD of the constructor value V under
   the transport in direction D along L at phi (S4 item 13): the field type
   at the parameters of L(r) and at the fills at R of the earlier fields.
   The fill of field k is
     forward: transp (fun j => line_k (r /\ j)) (phi \/ ~r) (field k of V),
     back: transpBack (fun j => line_k (r \/ j)) (phi \/ r) (field k of V),
   as transp_sigma moves the first part. A field type that uses no earlier
   field gets the fields of V, which it does not read. */
static const Value *family_field_at(Machine *m, KanDir d, const Value *line, const Value *phi, const Value *v, uint32_t field, const Value *r) {
  const Value *t = line_former(m, line_at(m, line, r), VAL_OP);
  const Value **fills;
  uint32_t p;
  uint32_t k;
  if (t == NULL)
    return NULL;
  if (!val_is(t, OP_FAMILY) || v->inst >= m->ctor_count || field >= m->ctors[v->inst].field_count || v->argc < t->argc + field)
    return internal(m, "a line that changes its type former");
  p = t->argc;
  if (!m->ctors[v->inst].fields[field].dependent)
    return field_type_at(m, v->inst, field, t, v->args + p);
  fills = arena_alloc(m->arena, ((size_t)field + 1u) * sizeof *fills);
  if (fills == NULL)
    return oom(m);
  for (k = 0; k < field; k++) {
    fills[k] = transport(m, d, fill_line(m, d, field_line(m, d, line, phi, v, k), r), fill_face(m, d, phi, r), v->args[p + k]);
    if (fills[k] == NULL)
      return NULL;
  }
  return field_type_at(m, v->inst, field, t, fills);
}

static const Value *kan_apply(Machine *m, const Value *k, const Value *r) {
  const Value *const *a = k->args;
  const Value *t;
  switch (k->tag) {
  case CLOS_LINE_PART:
    t = line_former(m, line_at(m, a[0], r), VAL_OP);
    if (t != NULL && k->field >= t->argc)
      return internal(m, "a line that changes its type former");
    return t == NULL ? NULL : t->args[k->field];
  case CLOS_PI_DOM:
    t = line_former(m, line_at(m, a[0], fill_point(m, dir_of(k), a[1], r)), VAL_PI);
    return t == NULL ? NULL : t->dom;
  case CLOS_SIGMA_DOM:
    t = line_former(m, line_at(m, a[0], fill_point(m, dir_of(k), a[1], r)), VAL_SIGMA);
    return t == NULL ? NULL : t->dom;
  case CLOS_PI_COD:
    return closure_apply(m, line_former(m, line_at(m, a[0], r), VAL_PI), pi_dom_fill(m, dir_opp(dir_of(k)), a[0], a[1], a[2], r));
  case CLOS_SIGMA_COD:
    return closure_apply(m, line_former(m, line_at(m, a[0], r), VAL_SIGMA), sigma_dom_fill(m, dir_of(k), a[0], a[1], a[2], r));
  case CLOS_TRANSP_PI:
    return transport(m, dir_of(k), kan_closure(m, VAL_PLAM, CLOS_PI_COD, k->field, 3, a[0], a[1], r), a[1], apply_value(m, a[2], pi_dom_fill(m, dir_opp(dir_of(k)), a[0], a[1], r, dir_source(m, dir_of(k)))));
  case CLOS_CONST:
    return a[0];
  case CLOS_SYS_APP:
    return apply_value(m, closure_apply(m, a[0], r), a[1]);
  case CLOS_SYS_PAPP:
    return path_apply(m, closure_apply(m, a[0], r), a[1], a[2], a[3]);
  case CLOS_SYS_SIGMA:
    return sigma_part(m, closure_apply(m, a[0], r), k->field);
  case CLOS_SYS_ARG:
    t = closure_apply(m, a[0], r);
    if (t != NULL && (t->kind != VAL_OP || k->field >= t->argc))
      return internal(m, "a system branch that changes its constructor");
    return t == NULL ? NULL : t->args[k->field];
  case CLOS_SYS_MEET:
    return closure_apply(m, a[0], ival_meet(m, a[1], r));
  case CLOS_COMP_BRANCH:
    return transport(m, dir_of(k), fill_line(m, dir_opp(dir_of(k)), a[1], r), fill_face(m, dir_opp(dir_of(k)), val_iend(m, 0), r), closure_apply(m, a[0], r));
  case CLOS_COMP_TURN:
    return comp_turn(m, a[0], a[1], r);
  case CLOS_LINE_JOIN:
    return line_at(m, a[0], ival_join(m, a[1], r));
  case CLOS_HCOMP_PI:
    t = closure_apply(m, a[0], r);
    if (t == NULL)
      return NULL;
    if (t->kind == VAL_UNIV)
      return apply_value(m, hcomp_stuck(m, a[0], a[1], a[2], a[3]), r);
    return hcomp(m, t, a[1], sys_map(m, a[2], CLOS_SYS_APP, 0, 1, r, NULL, NULL), apply_value(m, a[3], r));
  case CLOS_HCOMP_PATHP:
    return hcomp_pathp_at(m, a[0], a[1], a[2], a[3], r);
  case CLOS_SIGMA_FILL_COD:
    return closure_apply(m, a[0], hfill(m, a[0]->dom, a[1], a[2], a[3], r));
  case CLOS_TRANSP_PATHP:
    return transp_pathp_at(m, dir_of(k), a[0], a[1], a[2], r);
  case CLOS_PATHP_LINE:
    return closure_apply(m, line_former(m, line_at(m, a[0], r), VAL_PATHP), a[1]);
  case CLOS_PATHP_END:
    t = line_former(m, line_at(m, a[0], r), VAL_PATHP);
    return t == NULL ? NULL : t->args[k->field];
  case CLOS_SYS_FOLD:
    if (a[1]->argc < 2u)
      return internal(m, "a fold branch without its cases");
    return fold_family(m, k->field, a[1]->args, a[1]->argc - 2u, closure_apply(m, a[0], r));
  case CLOS_FAMILY_FIELD:
    return family_field_at(m, dir_from(a[3]), a[0], a[2], a[1], k->field, r);
  case CLOS_SYS_TRANSP:
    return transport(m, dir_of(k), a[1], a[2], closure_apply(m, a[0], r));
  case CLOS_LINE_MEET:
    return line_at(m, a[0], ival_meet(m, a[1], r));
  case CLOS_FOLD_PATH:
    if (a[3]->argc < 2u)
      return internal(m, "a folded path field without its cases");
    /* A stuck elim (S7 B1) holds the motive, the cases and x. */
    if (a[3]->op == OP_ELIM)
      return elim_at(m, k->field, a[3]->args, a[3]->argc, path_apply(m, a[0], r, a[1], a[2]));
    return fold_family(m, k->field, a[3]->args, a[3]->argc - 2u, path_apply(m, a[0], r, a[1], a[2]));
  case CLOS_FOLD_FACE:
    if (a[2]->argc < 2u)
      return internal(m, "a folded face without its cases");
    if (a[2]->op == OP_ELIM)
      return elim_at(m, k->field, a[2]->args, a[2]->argc, ctor_at2(m, a[0], a[1], r));
    return fold_family(m, k->field, a[2]->args, a[2]->argc - 2u, ctor_at2(m, a[0], a[1], r));
  case CLOS_GLUE_FILL:
    return apply_value(m, line_at(m, a[3], r), transport(m, dir_of(k), fill_line(m, dir_of(k), a[0], r), fill_face(m, dir_of(k), a[1], r), a[2]));
  case CLOS_CONTR_AT:
    return path_apply(m, apply_value(m, a[0], a[1]), r, a[2], a[1]);
  case CLOS_PATH_AT:
    return path_apply(m, a[0], r, a[1], a[2]);
  case CLOS_SYS_UNGLUE:
    /* Field 1: the parts of the Glue type a[1] are lines (transp_glue). */
    return k->field == 1u ? unglue_line(m, a[1], closure_apply(m, a[0], r), r) : unglue_value(m, a[1], closure_apply(m, a[0], r));
  case CLOS_GLUE_HFILL:
    return apply_value(m, sigma_part(m, sigma_part(m, a[0], 1), 0), hfill(m, sigma_part(m, a[0], 0), a[1], a[2], a[3], r));
  case CLOS_EQUIV_LINE:
    return apply_value(m, apply_value(m, domain_def(m, "Equiv"), a[1]), closure_apply(m, a[0], r));
  case CLOS_SCRIPT_BIND:
    return script_bind_apply(m, a[0], a[1], a[2], r);
  case CLOS_PART:
    return eval_isubst(m, a[0], k->field, r);
  case CLOS_NATIVE:
  case CLOS_CORE:
    break;
  }
  return internal(m, "a closure with an unknown tag");
}

static const Value *transp_list(Machine *m, KanDir d, const Value *line, const Value *phi, const Value *base) {
  Spine sp;
  const Value **items;
  const Value *tail;
  uint32_t i;
  if (!spine_of(m, base, &sp))
    return NULL;
  items = arena_alloc(m->arena, ((size_t)sp.count + 1u) * sizeof *items);
  if (items == NULL)
    return oom(m);
  for (i = 0; i < sp.count; i++) {
    items[i] = transp_part(m, d, line, 0, phi, sp.cells[i]->args[0]);
    if (items[i] == NULL)
      return NULL;
  }
  tail = scrut_of(sp.tail) == SCRUT_NEUTRAL ? transp_stuck(m, d, line, phi, sp.tail) : sp.tail;
  return build_list(m, items, sp.count, tail);
}

/* A boundary face may use the constructor's interval fields, but not a
   family parameter that can change along transport. */
static int ctor_interval_face(const Core *t, uint32_t dimensions) {
  if (t->kind == CORE_VAR)
    return t->index < dimensions;
  if (t->kind == CORE_IZERO || t->kind == CORE_IONE)
    return 1;
  if (t->kind == CORE_INEG)
    return ctor_interval_face(t->a, dimensions);
  if (t->kind == CORE_IMEET || t->kind == CORE_IJOIN)
    return ctor_interval_face(t->a, dimensions) && ctor_interval_face(t->b, dimensions);
  return 0;
}

/* Rebuilding a path constructor commutes with its boundary when each
   branch is a recursive field: both sides transport that field along L.
   General boundary terms need a boundary correction. Until that rule is
   implemented, retain the transport rather than change its endpoints. */
static int field_transport_boundary(const CtorInfo *ctor) {
  const Core *sys = ctor->boundary;
  uint32_t k;
  if (sys == NULL)
    return 1;
  if (sys->kind != CORE_OP || sys->op != OP_SYSTEM)
    return 0;
  for (k = 0; k + 1u < sys->argc; k += 2u) {
    const Core *branch = sys->args[k + 1u];
    uint32_t index;
    if (!ctor_interval_face(sys->args[k], ctor->interval_count)
        || branch->kind != CORE_PLAM || branch->b->kind != CORE_VAR
        || branch->b->index <= ctor->interval_count)
      return 0;
    /* A branch is under one extra, unused path binder. */
    index = branch->b->index - ctor->interval_count - 1u;
    if (index >= ctor->field_count || !ctor->fields[ctor->field_count - 1u - index].recursive)
      return 0;
  }
  return 1;
}

/* S4 item 11 (R7 (a)): L(i) = F (p i), a family with parameters. T is the
   transport in direction D along L at phi, S its source end and E its
   target end. A constructor goes into its point fields, each along its
   field type at the parameters of L (a recursive field along L itself);
   the interval fields do not change, and the parameters are those of L(E).
   A formal hcomp goes into its tubes and its base (CCHM):
   T (hcomp F(p S) psi u u0)
     = hcomp F(p E) psi (fun j => [ k -> T (u j) ]) (T u0). */
static const Value *transp_family(Machine *m, KanDir d, const Value *line, const Value *phi, const Value *base) {
  const Value *end = line_former(m, line_at(m, line, dir_source(m, dir_opp(d))), VAL_OP);
  const CtorInfo *ctor;
  const Value **args;
  const Value *sys;
  uint32_t q;
  uint32_t i;
  if (end == NULL)
    return NULL;
  if (val_is(base, OP_HCOMP) && base->argc == 4u) {
    sys = sys_map(m, base->args[2], CLOS_SYS_TRANSP, d, 2, line, phi, NULL);
    return sys == NULL ? NULL : hcomp(m, end, base->args[1], sys, transport(m, d, line, phi, base->args[3]));
  }
  if (!val_is(base, OP_CTOR) || base->inst >= m->ctor_count || !val_is(end, OP_FAMILY))
    return not_typed(m);
  ctor = &m->ctors[base->inst];
  q = end->argc + ctor->field_count;
  if (end->inst != ctor->family || base->argc != q + ctor->interval_count)
    return not_typed(m);
  if (!field_transport_boundary(ctor))
    return transp_stuck(m, d, line, phi, base); /* no boundary correction */
  args = arena_alloc(m->arena, ((size_t)base->argc + 1u) * sizeof *args);
  if (args == NULL)
    return oom(m);
  for (i = 0; i < end->argc; i++)
    args[i] = end->args[i];
  for (i = end->argc; i < q; i++) {
    args[i] = transport(m, d, field_line(m, d, line, phi, base, i - end->argc), phi, base->args[i]);
    if (args[i] == NULL)
      return NULL;
  }
  for (i = q; i < base->argc; i++)
    args[i] = base->args[i];
  return val_ctor(m, base->inst, args, base->argc);
}

/* Rules 3, 4 and 8 (R4 (a)): L(i) is the data type FORMER at a fresh i. A
   closed type gives the base; a constructor base goes into its arguments;
   a neutral base and a domain family are stuck. */
static const Value *transp_data(Machine *m, KanDir d, const Value *head, const Value *line, const Value *phi, const Value *base) {
  int neutral = scrut_of(base) == SCRUT_NEUTRAL;
  switch (head->op) {
  case OP_NAT: /* R27: a 0-ary base former has no path structure */
  case OP_FLAG:
  case OP_UNIT:
  case OP_BOOL:
  case OP_INT:
  case OP_TEXT:
  case OP_BYTES:
  case OP_SHA256_DIGEST:
  case OP_JSON:
  case OP_FS_PATH:
  case OP_UTC_TIME:
  case OP_INSTANT:
  case OP_DURATION:
  case OP_EXIT_CODE:
  case OP_FS_STAT:
  case OP_CMD_SPEC:
  case OP_HTTP_REQ:
  case OP_HTTP_RESP:
  case OP_TRUST_ANCHORS:
    return base;
  case OP_FIN:
  case OP_KMAP:
  case OP_GMAP:
  case OP_PATTERN:
  case OP_FOUND:
  case OP_PIECE:
  case OP_NONZERO:
  case OP_ADD_FITS:
  case OP_MUL_FITS: {
    const Value *at0 = line_at(m, line, val_iend(m, 0));
    uint32_t level = TRANSP_CONV_BASE + (m->depth + 1u) * 2048u;
    if (at0 == NULL)
      return NULL;
    if (conv_values(m, level, head, at0))
      return base;
    if (m->diag != NULL && m->diag->set)
      return NULL;
    break;
  }
  case OP_PROD:
    if (neutral)
      break;
    if (!val_is(base, OP_PAIR))
      return not_typed(m);
    return make(m, VAL_OP, OP_PAIR, 0, 2, transp_part(m, d, line, 0, phi, base->args[0]), transp_part(m, d, line, 1, phi, base->args[1]), NULL);
  case OP_SUM:
    if (neutral)
      break;
    if (!val_is(base, OP_INL) && !val_is(base, OP_INR))
      return not_typed(m);
    return make(m, VAL_OP, base->op, 0, 1, transp_part(m, d, line, val_is(base, OP_INL) ? 0u : 1u, phi, base->args[0]), NULL, NULL);
  case OP_OPTION:
    if (neutral)
      break;
    if (val_is(base, OP_NONE))
      return base;
    if (!val_is(base, OP_SOME))
      return not_typed(m);
    return make(m, VAL_OP, OP_SOME, 0, 1, transp_part(m, d, line, 0, phi, base->args[0]), NULL, NULL);
  case OP_LIST:
    if (neutral)
      break;
    return transp_list(m, d, line, phi, base);
  case OP_FAMILY:
    /* Indexed fibres and sibling sorts need their own field lines. Keep
       the transport neutral until those reductions are implemented. */
    if (head->inst < m->family_count && (m->families[head->inst].index_count > 0u || m->families[head->inst].block_count > 1u))
      break;
    /* S4 item 6 (R7 (a)): a family with no parameters is the same type at
       each point of the line by its form (not by regularity), so the base
       stays, also a neutral base or a formal hcomp. */
    if (head->inst < m->family_count && m->families[head->inst].param_count == 0u)
      return base;
    if (neutral)
      break;
    return transp_family(m, d, line, phi, base);
  case OP_GLUE:
    return transp_glue(m, d, line, phi, base);
  case OP_INTERVAL:
  case OP_UNIT_VAL:
  case OP_FLAG_YES:
  case OP_FLAG_NO:
  case OP_PAIR:
  case OP_INL:
  case OP_INR:
  case OP_NONE:
  case OP_SOME:
  case OP_NIL:
  case OP_CONS:
  case OP_PACK:
  case OP_CTOR:
  case OP_FIRST:
  case OP_SECOND:
  case OP_EITHER:
  case OP_OPTION_ELIM:
  case OP_ELIM:
  case OP_PURE:
  case OP_MAP:
  case OP_BIND:
  case OP_FOLD_NAT:
  case OP_FOLD_LIST:
  case OP_FOLD_FAMILY:
  case OP_UNFOLD:
  case OP_FILTER:
  case OP_WITNESS:
  case OP_PAYLOAD:
  case OP_NAT_ADD:
  case OP_NAT_SUB:
  case OP_NAT_EQ:
  case OP_NAT_LE:
  case OP_FLAG_IF:
  case OP_NAT_DIV:
  case OP_NAT_MOD:
  case OP_FM_LEN:
  case OP_PROJ:
  case OP_KMAP_OF:
  case OP_KMAP_GET:
  case OP_KMAP_SET:
  case OP_TRANSP:
  case OP_TRANSP_BACK:
  case OP_SYSTEM:
  case OP_HCOMP:
  case OP_FIN_ADD:
  case OP_FIN_NEG:
  case OP_FIN_CASE:
  case OP_GLUE_ELEM:
  case OP_UNGLUE:
  case OP_NONZERO_OF:
  case OP_NONZERO_VALUE:
  case OP_FITS:
  case OP_ADD_FITS_OF:
  case OP_MUL_FITS_OF:
  case OP_NAT_MUL:
  case OP_BOOL_TRUE:
  case OP_BOOL_FALSE:
  case OP_BOOL_AND:
  case OP_BOOL_OR:
  case OP_BOOL_NOT:
  case OP_BOOL_EQ:
  case OP_BOOL_IF:
  case OP_INT_ADD:
  case OP_INT_SUB:
  case OP_INT_MUL:
  case OP_INT_NEG:
  case OP_INT_EQ:
  case OP_INT_LT:
  case OP_INT_LE:
  case OP_INT_DIVMOD:
  case OP_NAT_TO_INT:
  case OP_INT_TO_NAT:
  case OP_LIST_LEN:
  case OP_LIST_APPEND:
  case OP_LIST_GET:
  case OP_GMAP_OF:
  case OP_MAP_INSERT:
  case OP_MAP_DELETE:
  case OP_MAP_LOOKUP:
  case OP_MAP_FOLD:
  case OP_MAP_SIZE:
  case OP_BYTES_LEN:
  case OP_BYTES_SLICE:
  case OP_BYTES_CONCAT:
  case OP_BYTES_EQ:
  case OP_BYTES_LT:
  case OP_TEXT_TO_BYTES:
  case OP_BYTES_TO_TEXT:
  case OP_BYTES_UTF8_ERROR:
  case OP_TEXT_LEN:
  case OP_TEXT_BYTE_LEN:
  case OP_TEXT_CONCAT:
  case OP_TEXT_EQ:
  case OP_TEXT_LT:
  case OP_TEXT_SLICE:
  case OP_TEXT_SPLIT:
  case OP_TEXT_JOIN:
  case OP_TEXT_TRIM:
  case OP_TEXT_REPLACE:
  case OP_TEXT_FIND:
  case OP_TEXT_STARTS_WITH:
  case OP_TEXT_ENDS_WITH:
  case OP_TEXT_LINES:
  case OP_TEXT_UPPER:
  case OP_TEXT_LOWER:
  case OP_INT_TO_TEXT:
  case OP_TEXT_TO_INT:
  case OP_PAT_NOTHING:
  case OP_PAT_EMPTY:
  case OP_PAT_LITERAL:
  case OP_PAT_ANY_CHAR:
  case OP_PAT_NOT_NEWLINE:
  case OP_PAT_DIGIT:
  case OP_PAT_LETTER:
  case OP_PAT_WHITESPACE:
  case OP_PAT_WORD_CHAR:
  case OP_PAT_ONE_OF:
  case OP_PAT_IN_RANGE:
  case OP_PAT_ANY_CHAR_EXCEPT:
  case OP_PAT_THEN:
  case OP_PAT_OR:
  case OP_PAT_ZERO_OR_MORE:
  case OP_PAT_ONE_OR_MORE:
  case OP_PAT_OPTIONAL:
  case OP_PAT_EXACTLY:
  case OP_PAT_AT_LEAST:
  case OP_PAT_BETWEEN:
  case OP_PAT_ZERO_OR_MORE_FEWEST:
  case OP_PAT_ONE_OR_MORE_FEWEST:
  case OP_PAT_OPTIONAL_FEWEST:
  case OP_PAT_AT_LEAST_FEWEST:
  case OP_PAT_BETWEEN_FEWEST:
  case OP_PAT_TEXT_START:
  case OP_PAT_TEXT_END:
  case OP_PAT_LINE_START:
  case OP_PAT_LINE_END:
  case OP_PAT_WORD_BOUNDARY:
  case OP_PAT_NOT_WORD_BOUNDARY:
  case OP_PAT_AHEAD:
  case OP_PAT_NOT_AHEAD:
  case OP_PAT_BEHIND:
  case OP_PAT_NOT_BEHIND:
  case OP_PAT_IGNORE_CASE:
  case OP_PAT_THEN_SKIP:
  case OP_PAT_SKIP_THEN:
  case OP_PAT_PURE:
  case OP_PAT_MAP:
  case OP_PAT_MATCHED:
  case OP_PAT_SPAN:
  case OP_PAT_MATCH_WHOLE:
  case OP_PAT_MATCH_PREFIX:
  case OP_PAT_FIND:
  case OP_PAT_CONTAINS:
  case OP_PAT_SCAN:
  case OP_PAT_FIND_ALL:
  case OP_PAT_REPLACE_ALL:
  case OP_PAT_REPLACE_FIRST:
  case OP_PAT_SPLIT:
  case OP_PAT_COUNT:
  case OP_FOUND_OF:
  case OP_FOUND_START:
  case OP_FOUND_END:
  case OP_FOUND_VALUE:
  case OP_PIECE_GAP:
  case OP_PIECE_HIT:
  case OP_FOLD_PIECE:
  case OP_SHA256_OF:
  case OP_SHA256:
  case OP_SHA256_TO_BYTES:
  case OP_HEX_ENCODE:
  case OP_HEX_DECODE:
  case OP_BASE64_ENCODE:
  case OP_BASE64_DECODE:
  case OP_JSON_DEC_OF:
  case OP_JSON_NULL:
  case OP_JSON_BOOL:
  case OP_JSON_INT:
  case OP_JSON_DECIMAL:
  case OP_JSON_TEXT:
  case OP_JSON_ARRAY:
  case OP_JSON_OBJECT:
  case OP_JSON_IS_NULL:
  case OP_JSON_AS_BOOL:
  case OP_JSON_AS_INT:
  case OP_JSON_AS_DECIMAL:
  case OP_JSON_AS_TEXT:
  case OP_JSON_AS_ARRAY:
  case OP_JSON_AS_OBJECT:
  case OP_JSON_FIELD:
  case OP_JSON_INDEX:
  case OP_JSON_DECODE:
  case OP_JSON_ERROR:
  case OP_JSON_PRINT:
  case OP_FS_PATH_OF:
  case OP_FS_PATH_MAKE:
  case OP_FS_PATH_BYTES:
  case OP_UTC_TIME_OF:
  case OP_UTC_TIME_MICROS:
  case OP_UTC_TIME_OF_MICROS:
  case OP_FORMAT_ISO8601:
  case OP_ISO8601_PARSE:
  case OP_INSTANT_OF:
  case OP_INSTANT_SINCE:
  case OP_DURATION_OF:
  case OP_DURATION_OF_NANOS:
  case OP_DURATION_NANOS:
  case OP_EXIT_CODE_OF:
  case OP_EXIT_CODE_CLAMP:
  case OP_EXIT_CODE_NAT:
  case OP_SCRIPT_BIND:
  case OP_FS_PATH_JOIN:
  case OP_FS_PATH_PARENT:
  case OP_FS_PATH_NAME:
  case OP_FS_PATH_EXT:
  case OP_FS_GLOB_MATCH:
  case OP_FS_STAT_OF:
  case OP_FS_STAT_KIND_CODE:
  case OP_FS_STAT_SIZE:
  case OP_FS_STAT_MODIFIED:
  case OP_FS_STAT_MODE:
  case OP_CMD_SPEC_OF:
  case OP_CMD_SPEC_MAKE:
  case OP_CMD_WITH_CWD:
  case OP_CMD_WITH_ENV:
  case OP_CMD_CLEAR_ENV:
  case OP_HTTP_REQ_OF:
  case OP_HTTP_REQ_MAKE:
  case OP_HTTP_WITH_HEADER:
  case OP_HTTP_RESP_OF:
  case OP_HTTP_RESP_STATUS:
  case OP_HTTP_RESP_HEADER:
  case OP_HTTP_RESP_BODY:
  case OP_TRUST_ANCHORS_OF:
  case OP_TRUST_PEM_PARSE:
  case OP_TRUST_ANCHORS_COUNT:
  case OP_BYTES_DOT_I16:
    return internal(m, "a transport along a line that is not a type");
  }
  return transp_stuck(m, d, line, phi, base);
}

/* Rule 6: L(i) = Sigma (x : A i) (B i x). The base goes through its
   projections, so a neutral base moves too. The first part is the fill at
   the end where D stops. */
static const Value *transp_sigma(Machine *m, KanDir d, const Value *line, const Value *phi, const Value *base) {
  const Value *one[1];
  const Value *u;
  const Value *v;
  one[0] = base;
  u = reduce_part(m, OP_WITNESS, one, 1, OP_PACK, 0);
  v = reduce_part(m, OP_PAYLOAD, one, 1, OP_PACK, 1);
  return make(m, VAL_OP, OP_PACK, 0, 2, sigma_dom_fill(m, d, line, phi, u, dir_source(m, dir_opp(d))), transport(m, d, kan_closure(m, VAL_PLAM, CLOS_SIGMA_COD, d, 3, line, phi, u), phi, v), NULL);
}

/* transp L phi a (FORWARD) and transpBack L phi a (BACK), the rules in
   order. */
static const Value *transport(Machine *m, KanDir d, const Value *line, const Value *phi, const Value *base) {
  const Value *face;
  const Value *head;
  if (line == NULL || phi == NULL || base == NULL || !spend(m, 1))
    return NULL;
  face = face_norm(m, phi);
  if (face == NULL)
    return NULL;
  /* Rule 1: phi is true. */
  if (ival_is_end(face, 1))
    return base;
  head = line_head(m, line);
  if (head == NULL)
    return NULL;
  switch (head->kind) {
  case VAL_UNIV: /* rule 2 */
    return base;
  case VAL_OP: /* rules 3, 4, 8 */
    return transp_data(m, d, head, line, face, base);
  case VAL_PI: /* rule 5 */
    return kan_closure(m, VAL_LAM, CLOS_TRANSP_PI, d, 3, line, face, base);
  case VAL_SIGMA: /* rule 6 */
    return transp_sigma(m, d, line, face, base);
  case VAL_NAT:
  case VAL_INT:
  case VAL_TEXT:
  case VAL_BYTES:
  case VAL_LAM:
  case VAL_PLAM:
  case VAL_IVAL:
    return internal(m, "a transport along a line that is not a type");
  case VAL_PATHP: /* rule 7 */
    return kan_closure(m, VAL_PLAM, CLOS_TRANSP_PATHP, d, 3, line, face, base);
  case VAL_VAR:
  case VAL_APP:
  case VAL_STUCK:
  case VAL_PAPP:
    break;
  }
  /* Rule 9: a neutral line. */
  return transp_stuck(m, d, line, face, base);
}

static const Value *transp(Machine *m, const Value *line, const Value *phi, const Value *base) {
  return transport(m, KAN_FORWARD, line, phi, base);
}

const Value *val_transp(Machine *m, const Value *line, const Value *phi, const Value *base) {
  return transp(m, line, phi, base);
}

/* hcomp, comp and hfill. A system is a
   VAL_OP OP_SYSTEM with the arguments key0, branch0, key1, branch1, ...;
   each branch is a PLAM over the tube variable. */

/* Normalize face keys and discard unreachable branches before applying
   constructor projections or comparing generated systems. */
static const Value *system_value(Machine *m, const Value *const *args, uint32_t argc) {
  const Value **live;
  const Value *key;
  uint32_t k;
  uint32_t n = 0;
  live = arena_alloc(m->arena, ((size_t)argc + 1u) * sizeof *live);
  if (live == NULL)
    return oom(m);
  for (k = 0; k + 1u < argc; k += 2u) {
    key = face_norm(m, args[k]);
    if (key == NULL)
      return NULL;
    if (!ival_is_end(key, 0)) {
      live[n++] = key;
      live[n++] = args[k + 1u];
    }
  }
  return val_op(m, VAL_OP, OP_SYSTEM, 0, 0, live, n);
}

/* Append a single live, normalized key and its restricted branch. Keep the
   pairs in order and materialize the system once. Rebuilding every prefix
   here would retain quadratic space in the arena. */
static int sys_push(Machine *m, ValBuf *out, const Value *key, const Value *branch) {
  return branch != NULL && buf_push(m, out, key) && buf_push(m, out, branch);
}

static const Value *sys_finish(Machine *m, const ValBuf *out) {
  return val_op(m, VAL_OP, OP_SYSTEM, 0, 0, out->items, out->count);
}

/* Append BRANCH on the face KEY: one branch for each conjunction of KEY,
   with the whole BRANCH restricted to that conjunction (on_conj). BRANCH is a
   closure, so its parts change before a reduction uses them. A neutral part
   that stays open can later reduce to a glue element of the outer type, and
   unglue at the type of the branch then gives the wrong part. */
static int sys_on(Machine *m, ValBuf *out, const Value *key, const Value *branch) {
  const Value *face = key == NULL ? NULL : face_norm(m, key);
  const Value *part;
  uint32_t j;
  if (face == NULL || branch == NULL)
    return 0;
  for (j = 0; j < face->conj_count; j++) {
    part = on_conj(m, branch, &face->conj[j], 0);
    if (!sys_push(m, out, face_part(m, face, j), part))
      return 0;
  }
  return 1;
}

/* SYS with each branch b replaced by the closure TAG of b and the EXTRA
   values X, Y, Z, on the key of b (sys_on). */
static int sys_map_into(Machine *m, ValBuf *out, const Value *sys, ClosTag tag, uint32_t field, uint32_t extra, const Value *x, const Value *y, const Value *z) {
  uint32_t k;
  if (sys == NULL)
    return 0;
  for (k = 0; k + 1u < sys->argc; k += 2u)
    if (!sys_on(m, out, sys->args[k], kan_closure4(m, VAL_PLAM, tag, field, extra + 1u, sys->args[k + 1u], x, y, z)))
      return 0;
  return 1;
}

static const Value *sys_map(Machine *m, const Value *sys, ClosTag tag, uint32_t field, uint32_t extra, const Value *x, const Value *y, const Value *z) {
  ValBuf out = {0};
  return sys_map_into(m, &out, sys, tag, field, extra, x, y, z) ? sys_finish(m, &out) : NULL;
}

static const Value *constant_line(Machine *m, const Value *v) {
  return kan_closure(m, VAL_PLAM, CLOS_CONST, 0, 1, v, NULL, NULL);
}

static const Value *hcomp_stuck(Machine *m, const Value *ty, const Value *phi, const Value *sys, const Value *base) {
  const Value *args[4];
  args[0] = ty;
  args[1] = phi;
  args[2] = sys;
  args[3] = base;
  return val_op(m, VAL_STUCK, OP_HCOMP, 0, 0, args, 4);
}

/* 1 when TY is a domain family with a path constructor (a HIT). */
static int hit_type(const Machine *m, const Value *ty) {
  const FamilyInfo *f;
  uint32_t k;
  if (!val_is(ty, OP_FAMILY) || ty->inst >= m->family_count)
    return 0;
  f = &m->families[ty->inst];
  for (k = 0; k < f->ctor_count; k++)
    if (f->first_ctor + k < m->ctor_count && m->ctors[f->first_ctor + k].interval_count > 0u)
      return 1;
  return 0;
}

/* hcomp at a HIT with no true key (S4 R3 (a)): a canonical value, never
   VAL_STUCK (conv_loop rejects VAL_OP against VAL_STUCK). There is no
   regularity, so this holds also at i0 and with a neutral base. */
static const Value *hcomp_formal(Machine *m, const Value *ty, const Value *phi, const Value *sys, const Value *base) {
  const Value *args[4];
  args[0] = ty;
  args[1] = phi;
  args[2] = sys;
  args[3] = base;
  return val_op(m, VAL_OP, OP_HCOMP, 0, 0, args, 4);
}

/* fun (k : I) => fold (p @ k) for the path field FIELD of the constructor
   value X (S4 item 14). The ends of p are the fields ENDS of X. The
   closure reads the cases from a stuck fold of X. */
static const Value *fold_path_field(Machine *m, uint32_t family, const Value *const *cases, uint32_t ncases, const Value *x, uint32_t field) {
  const FieldInfo *f = &m->ctors[x->inst].fields[field];
  uint32_t p = m->families[family].param_count;
  return kan_closure4(m, VAL_PLAM, CLOS_FOLD_PATH, field_sort(f, family), 4u, x->args[p + field], x->args[p + f->ends[0]], x->args[p + f->ends[1]], stuck_fold(m, family, cases, ncases, x));
}

/* fold (hcomp F phi u u0) = hcomp RES phi (fun i => [ k -> fold (u i) ])
   (fold u0). CASES holds NCASES cases, then RES. The branches read the
   cases from a stuck fold of X (CLOS_SYS_FOLD). */
static const Value *fold_hcomp(Machine *m, uint32_t family, const Value *const *cases, uint32_t ncases, const Value *x) {
  const Value *pack = stuck_fold(m, family, cases, ncases, x);
  const Value *sys = pack == NULL ? NULL : sys_map(m, x->args[2], CLOS_SYS_FOLD, family, 1, pack, NULL, NULL);
  const Value *base = sys == NULL ? NULL : fold_family(m, family, cases, ncases, x->args[3]);
  return base == NULL ? NULL : hcomp(m, fold_res(m, family, cases, ncases), x->args[1], sys, base);
}

/* The index of the branch of SYS under the first true (i1) key, or
   sys->argc when no key is true. hcomp and Glue use this search. */
static uint32_t true_branch(Machine *m, const Value *sys) {
  uint32_t k;
  for (k = 0; k + 1u < sys->argc; k += 2u)
    if (ival_is_end(face_norm(m, sys->args[k]), 1))
      return k + 1u;
  return sys->argc;
}

/* phi is true, so the join of the keys is true and one key is i1: the
   result is its branch at i1. */
static const Value *hcomp_true(Machine *m, const Value *ty, const Value *phi, const Value *sys, const Value *base) {
  uint32_t k = true_branch(m, sys);
  if (k < sys->argc)
    return closure_apply(m, sys->args[k], val_iend(m, 1));
  return hit_type(m, ty) ? hcomp_formal(m, ty, phi, sys, base) : hcomp_stuck(m, ty, phi, sys, base);
}

/* The type of the argument FIELD of the constructor value V in the data
   type TY, or NULL. */
static const Value *data_field_type(const Value *ty, const Value *v, uint32_t field) {
  if (val_is(v, OP_PAIR) && val_is(ty, OP_PROD) && field < 2u)
    return ty->args[field];
  if ((val_is(v, OP_INL) && val_is(ty, OP_SUM)) || (val_is(v, OP_SOME) && val_is(ty, OP_OPTION)) || (val_is(v, OP_CONS) && val_is(ty, OP_LIST) && field == 0u))
    return ty->args[0];
  if (val_is(v, OP_INR) && val_is(ty, OP_SUM))
    return ty->args[1];
  return val_is(v, OP_CONS) && val_is(ty, OP_LIST) ? ty : NULL;
}

/* 1 when the branch B at a fresh i has the head of V: the same literal or
   the same constructor (the K10 head test). */
static int same_head_at(Machine *m, const Value *b, const Value *v) {
  const Value *x = closure_apply(m, b, fresh_ivar(m));
  if (x == NULL)
    return 0;
  if (v->kind == VAL_NAT)
    return x->kind == VAL_NAT && x->nat == v->nat;
  return x->kind == VAL_OP && x->op == v->op && x->inst == v->inst && x->argc == v->argc;
}

/* A data type (R4 (a)): each live branch at a fresh i has the head of u0.
   A literal or a nullary constructor gives u0; a constructor with
   arguments goes into them. A neutral u0, a domain family and a head
   mismatch are stuck. */
static const Value *hcomp_data(Machine *m, const Value *ty, const Value *phi, const Value *sys, const Value *base) {
  const Value **args;
  const Value *field;
  uint32_t k;
  if (hit_type(m, ty))
    return hcomp_formal(m, ty, phi, sys, base);
  if (val_is(ty, OP_FAMILY) || scrut_of(base) == SCRUT_NEUTRAL || (base->kind != VAL_NAT && base->kind != VAL_OP))
    return hcomp_stuck(m, ty, phi, sys, base);
  for (k = 0; k + 1u < sys->argc; k += 2u)
    if (!ival_is_end(face_norm(m, sys->args[k]), 0) && !same_head_at(m, sys->args[k + 1u], base))
      return hcomp_stuck(m, ty, phi, sys, base);
  if (base->kind != VAL_OP || base->argc == 0u) /* R27: a literal is the base */
    return base;
  args = arena_alloc(m->arena, ((size_t)base->argc + 1u) * sizeof *args);
  if (args == NULL)
    return oom(m);
  for (k = 0; k < base->argc; k++) {
    field = data_field_type(ty, base, k);
    if (field == NULL || field->kind == VAL_UNIV)
      return hcomp_stuck(m, ty, phi, sys, base);
    args[k] = hcomp(m, field, phi, sys_map(m, sys, CLOS_SYS_ARG, k, 0, NULL, NULL, NULL), base->args[k]);
    if (args[k] == NULL)
      return NULL;
  }
  return val_op(m, VAL_OP, base->op, base->inst, base->field, args, base->argc);
}

/* Sigma: the first part is an hcomp in A; the second part is a comp along
   i |-> B (the hfill of the first part at i). */
static const Value *hcomp_sigma(Machine *m, const Value *ty, const Value *phi, const Value *sys, const Value *base) {
  const Value *w;
  const Value *cod;
  const Value *u = sigma_part(m, base, 0);
  const Value *v = sigma_part(m, base, 1);
  const Value *first = sys_map(m, sys, CLOS_SYS_SIGMA, 0, 0, NULL, NULL, NULL);
  const Value *second = sys_map(m, sys, CLOS_SYS_SIGMA, 1, 0, NULL, NULL, NULL);
  if (ty->dom->kind == VAL_UNIV)
    return hcomp_stuck(m, ty, phi, sys, base);
  w = hcomp(m, ty->dom, phi, first, u);
  cod = w == NULL ? NULL : closure_apply(m, ty, w);
  if (cod == NULL)
    return NULL;
  if (cod->kind == VAL_UNIV)
    return hcomp_stuck(m, ty, phi, sys, base);
  return make(m, VAL_OP, OP_PACK, 0, 2, w, comp(m, kan_closure4(m, VAL_PLAM, CLOS_SIGMA_FILL_COD, 0, 4, ty, phi, first, u), phi, second, v), NULL);
}

/* PathP at j: hcomp (A j) (phi \/ ~j \/ j) [sys @ j, ~j -> a, j -> b]
   (u0 @ j), with a and b the ends of the path type. */
static const Value *hcomp_pathp_at(Machine *m, const Value *ty, const Value *phi, const Value *sys, const Value *base, const Value *j) {
  const Value *a = ty->args[0];
  const Value *b = ty->args[1];
  const Value *at = closure_apply(m, ty, j);
  const Value *nj = ival_neg(m, j);
  ValBuf s = {0};
  if (at == NULL)
    return NULL;
  if (at->kind == VAL_UNIV)
    return path_apply(m, hcomp_stuck(m, ty, phi, sys, base), j, a, b);
  if (!sys_map_into(m, &s, sys, CLOS_SYS_PAPP, 0, 3, j, a, b)
      || !sys_on(m, &s, nj, constant_line(m, a))
      || !sys_on(m, &s, j, constant_line(m, b)))
    return NULL;
  return hcomp(m, at, ival_join(m, phi, ival_join(m, nj, j)), sys_finish(m, &s), path_apply(m, base, j, a, b));
}

/* Rule 7 at r, D the direction of the transport and of the comp:
   comp_D (fun i => L(i) at r) (phi \/ ~r \/ r)
   [phi -> p0 @ r, ~r -> the i0 end of L(i), r -> the i1 end of L(i)]
   (p0 @ r). The type of p0 is L at the source end of D. The ival_neg makes
   a key of the system, not a point of a line. */
static const Value *transp_pathp_at(Machine *m, KanDir d, const Value *line, const Value *phi, const Value *base, const Value *r) {
  const Value *t = line_former(m, line_at(m, line, dir_source(m, d)), VAL_PATHP);
  const Value *end = line_former(m, line_at(m, line, dir_source(m, dir_opp(d))), VAL_PATHP);
  const Value *at = end == NULL ? NULL : closure_apply(m, end, r);
  const Value *nr = ival_neg(m, r);
  const Value *p = t == NULL ? NULL : path_apply(m, base, r, t->args[0], t->args[1]);
  ValBuf s = {0};
  if (at == NULL)
    return NULL;
  if (at->kind == VAL_UNIV)
    return path_apply(m, transp_stuck(m, d, line, phi, base), r, end->args[0], end->args[1]);
  if (!sys_on(m, &s, phi, constant_line(m, p))
      || !sys_on(m, &s, nr, kan_closure(m, VAL_PLAM, CLOS_PATHP_END, 0, 1, line, NULL, NULL))
      || !sys_on(m, &s, r, kan_closure(m, VAL_PLAM, CLOS_PATHP_END, 1, 1, line, NULL, NULL)))
    return NULL;
  return comp_dir(m, d, kan_closure(m, VAL_PLAM, CLOS_PATHP_LINE, 0, 2, line, r, NULL), ival_join(m, phi, ival_join(m, nr, r)), sys_finish(m, &s), p);
}

/* hfill A phi sys u0 r = hcomp A (phi \/ ~r) [j |-> sys (r /\ j),
   ~r -> u0] u0. */
static const Value *hfill(Machine *m, const Value *ty, const Value *phi, const Value *sys, const Value *base, const Value *r) {
  const Value *nr = ival_neg(m, r);
  ValBuf s = {0};
  if (!sys_map_into(m, &s, sys, CLOS_SYS_MEET, 0, 1, r, NULL, NULL)
      || !sys_on(m, &s, nr, constant_line(m, base)))
    return NULL;
  return hcomp(m, ty, ival_join(m, phi, nr), sys_finish(m, &s), base);
}

/* The tube TUBE of a comp in direction BACK along L, at r:
   pathSym (L i0) (w i0) (w i1) w @ r, where
   w i = transpBack (fun k => L (i /\ k)) (~i) (TUBE i) is in L(i0).
   The hcomp starts at i0 and TUBE starts at i1, so w is turned. The end i1
   has a rule: there the hcomp of pathSym is its true branch w i0. The rule
   comes before w i1, which is a full transport of TUBE i1. In U the hcomp
   makes a Glue, so there i1 also goes through pathSym. */
static const Value *comp_turn(Machine *m, const Value *tube, const Value *line, const Value *r) {
  const Value *w = kan_closure(m, VAL_PLAM, CLOS_COMP_BRANCH, KAN_BACK, 2, tube, line, NULL);
  const Value *w0 = w == NULL ? NULL : line_at(m, w, val_iend(m, 0));
  const Value *l0 = line_at(m, line, val_iend(m, 0));
  const Value *w1;
  const Value *p;
  if (r == NULL || w0 == NULL || l0 == NULL)
    return NULL;
  if (ival_is_end(r, 1) && l0->kind != VAL_UNIV)
    return w0;
  w1 = line_at(m, w, val_iend(m, 1));
  if (w1 == NULL)
    return NULL;
  p = apply_value(m, apply_value(m, apply_value(m, apply_value(m, domain_def(m, "pathSym"), l0), w0), w1), w);
  return p == NULL ? NULL : path_apply(m, p, r, w1, w0);
}

/* comp_D L phi sys u = hcomp L(t) phi [tubes] (T_D L i0 u), with t the
   target end of D and T_D the transport in direction D. A tube forward is
   i |-> transp (fun j => L (i \/ j)) i (sys i), back it is comp_turn. */
static const Value *comp_dir(Machine *m, KanDir d, const Value *line, const Value *phi, const Value *sys, const Value *base) {
  return hcomp(m, line_at(m, line, dir_source(m, dir_opp(d))), phi, sys_map(m, sys, d == KAN_FORWARD ? CLOS_COMP_BRANCH : CLOS_COMP_TURN, 0, 1, line, NULL, NULL), transport(m, d, line, val_iend(m, 0), base));
}

static const Value *comp(Machine *m, const Value *line, const Value *phi, const Value *sys, const Value *base) {
  return comp_dir(m, KAN_FORWARD, line, phi, sys, base);
}

/* hcomp A phi sys u0, the rules in order. */
static const Value *hcomp(Machine *m, const Value *ty, const Value *phi, const Value *sys, const Value *base) {
  const Value *face;
  if (ty == NULL || phi == NULL || sys == NULL || base == NULL || !spend(m, 1))
    return NULL;
  face = face_norm(m, phi);
  if (face == NULL)
    return NULL;
  /* In U a true key goes to hcomp_univ: its Glue reduces to the same type. */
  if (ival_is_end(face, 1) && ty->kind != VAL_UNIV)
    return hcomp_true(m, ty, face, sys, base);
  switch (ty->kind) {
  case VAL_PI:
    return kan_closure4(m, VAL_LAM, CLOS_HCOMP_PI, 0, 4, ty, face, sys, base);
  case VAL_SIGMA:
    return hcomp_sigma(m, ty, face, sys, base);
  case VAL_PATHP:
    return kan_closure4(m, VAL_PLAM, CLOS_HCOMP_PATHP, 0, 4, ty, face, sys, base);
  case VAL_OP:
    if (val_is(ty, OP_GLUE) && ty->argc == 3u)
      return hcomp_glue(m, ty, face, sys, base);
    return hcomp_data(m, ty, face, sys, base);
  case VAL_UNIV:
    return hcomp_univ(m, face, sys, base);
  case VAL_NAT:
  case VAL_INT:
  case VAL_TEXT:
  case VAL_BYTES:
  case VAL_LAM:
  case VAL_PLAM:
  case VAL_IVAL:
    return internal(m, "an hcomp in a value that is not a type");
  case VAL_VAR:
  case VAL_APP:
  case VAL_STUCK:
  case VAL_PAPP:
    break;
  }
  return hcomp_stuck(m, ty, face, sys, base);
}

/* A constructor value (S4 R2 (a)). The boundary of a path constructor is
   over the parameters, the point fields and the interval fields, in that
   order: at a true face the value is the branch, else it is the OP_CTOR
   value. `loop i0` is `base`. A point constructor has no boundary. Only the
   branch of the first true key is evaluated, the one that true_branch gives:
   a true key does not change ENV, and eval_system would make each branch at
   each conjunction of its key. */
static const Value *reduce_ctor(Machine *m, uint32_t inst, uint32_t field, const Value *const *a, uint32_t n) {
  const Env *env = NULL;
  const Core *b;
  const Value *sys;
  const Value *key;
  const Value *body;
  uint32_t i;
  uint32_t k;
  if (inst >= m->ctor_count || m->ctors[inst].boundary == NULL)
    return val_op(m, VAL_OP, OP_CTOR, inst, field, a, n);
  b = m->ctors[inst].boundary;
  for (i = 0; i < n; i++) {
    env = env_push(m, env, a[i]);
    if (env == NULL)
      return NULL;
  }
  if (b->kind != CORE_OP || b->op != OP_SYSTEM) {
    sys = eval_core(m, env, b);
    if (sys == NULL)
      return NULL;
    k = true_branch(m, sys);
    return k < sys->argc ? closure_apply(m, sys->args[k], val_iend(m, 1)) : val_op(m, VAL_OP, OP_CTOR, inst, field, a, n);
  }
  for (k = 0; k + 1u < b->argc; k += 2u) {
    key = face_norm(m, eval_core(m, env, b->args[k]));
    if (key == NULL)
      return NULL;
    if (ival_is_end(key, 1)) {
      body = eval_core(m, env, b->args[k + 1u]);
      return body == NULL ? NULL : closure_apply(m, body, val_iend(m, 1));
    }
  }
  return val_op(m, VAL_OP, OP_CTOR, inst, field, a, n);
}

const Value *val_ctor(Machine *m, uint32_t inst, const Value *const *a, uint32_t n) {
  return reduce_ctor(m, inst, 0, a, n);
}

/* Glue. SYS is an OP_SYSTEM value as hcomp
   stores it. A Glue branch does not use its tube variable, so the branch
   at i1 is the branch at any point. */

/* The Glue operation OP over the N arguments A, with the face at index PHI
   normalized, as hcomp stores its face. */
static const Value *glue_op(Machine *m, ValKind kind, Op op, const Value *const *a, uint32_t n, uint32_t phi) {
  const Value *args[4];
  uint32_t i;
  for (i = 0; i < n && i < 4u; i++)
    args[i] = i == phi ? face_norm(m, a[i]) : a[i];
  return val_op(m, kind, op, 0, 0, args, i);
}

/* The branch of SYS under its first true key, at i1, in *OUT. 0 when no
   key is true. */
static int glue_true(Machine *m, const Value *sys, const Value **out) {
  uint32_t k = true_branch(m, sys);
  if (k >= sys->argc)
    return 0;
  *out = line_at(m, sys->args[k], val_iend(m, 1));
  return 1;
}

/* Glue A phi sys: a true key gives T, the witness of its branch pack T e.
   Else Glue is a type. */
static const Value *reduce_glue(Machine *m, const Value *const *a, uint32_t n) {
  const Value *branch = NULL;
  if (glue_true(m, a[2], &branch))
    return sigma_part(m, branch, 0);
  return glue_op(m, VAL_OP, OP_GLUE, a, n, 1);
}

/* glue sys a (args phi, sys, a): a true key gives t, its branch. Else glue
   is canonical. */
static const Value *reduce_glue_elem(Machine *m, const Value *const *a, uint32_t n) {
  const Value *branch = NULL;
  return glue_true(m, a[1], &branch) ? branch : glue_op(m, VAL_OP, OP_GLUE_ELEM, a, n, 0);
}

/* The glue element (args phi, sys, a) that a Kan rule makes. CAP is an
   OP_SYSTEM value: the face of the rule and its value there. A true key of
   CAP gives its branch at i1, as transport and hcomp do for a true face, and
   this test is the first one, as there. Else the node keeps CAP in its field
   dom, for a later substitution. A branch of SYS gets no CAP. The node is a
   copy, because a node can be shared. */
static const Value *glue_elem_cap(Machine *m, const Value *const *a, const Value *cap) {
  const Value *branch = NULL;
  const Value *r;
  Value *out;
  if (cap != NULL && glue_true(m, cap, &branch))
    return branch;
  if (glue_true(m, a[1], &branch))
    return branch;
  r = glue_op(m, VAL_OP, OP_GLUE_ELEM, a, 3, 0);
  if (r == NULL || cap == NULL || cap->argc == 0u)
    return r;
  out = arena_alloc(m->arena, sizeof *out);
  if (out == NULL)
    return oom(m);
  *out = *r;
  out->dom = cap;
  return out;
}

/* unglue A phi sys g. A true key gives witness e
   g, with e the payload of its branch pack T e. Test this first: its
   branch type may itself be Glue, with a glue constructor for g. Else
   unglue (glue sys a) is a, and a neutral g leaves unglue stuck. */
static const Value *reduce_unglue(Machine *m, const Value *const *a, uint32_t n) {
  const Value *branch = NULL;
  if (glue_true(m, a[2], &branch))
    return apply_value(m, sigma_part(m, sigma_part(m, branch, 1), 0), a[3]);
  if (val_is(a[3], OP_GLUE_ELEM) && a[3]->argc == 3u)
    return a[3]->args[2];
  return glue_op(m, VAL_STUCK, OP_UNGLUE, a, n, 1);
}

/* unglue G at the Glue type TY (args A, phi, sys), or NULL for a NULL G. */
static const Value *unglue_value(Machine *m, const Value *ty, const Value *g) {
  const Value *ua[4];
  if (g == NULL)
    return NULL;
  ua[0] = ty->args[0];
  ua[1] = ty->args[1];
  ua[2] = ty->args[2];
  ua[3] = g;
  return reduce_unglue(m, ua, 4);
}

/* unglue G at the Glue type at R of a line. TY is a Glue container, and each
   of its parts (A, phi, sys) is a line. NULL for a NULL G. */
static const Value *unglue_line(Machine *m, const Value *ty, const Value *g, const Value *r) {
  const Value *ua[4];
  uint32_t i;
  if (g == NULL)
    return NULL;
  for (i = 0; i < 3u; i++) {
    ua[i] = line_at(m, ty->args[i], r);
    if (ua[i] == NULL)
      return NULL;
  }
  ua[3] = g;
  return reduce_unglue(m, ua, 4);
}

/* The tubes of SYS under unglue at the Glue type TY, with one branch for each
   conjunction of each key. The tube and TY are restricted to that conjunction
   first. On that face, a key of TY can be true, and unglue is then the
   equivalence of its branch. With TY open, unglue gives the base of a glue
   element, also when the element has a different Glue type on the face. */
static int sys_unglue(Machine *m, ValBuf *out, const Value *ty, const Value *sys) {
  const Value *parts = sys == NULL ? NULL : sys_split(m, sys);
  const Value *tube;
  const Value *type;
  uint32_t k;
  if (parts == NULL)
    return 0;
  for (k = 0; k + 1u < parts->argc; k += 2u) {
    tube = on_conj(m, parts->args[k + 1u], &parts->args[k]->conj[0], 0);
    type = on_conj(m, ty, &parts->args[k]->conj[0], 1);
    if (tube == NULL || type == NULL || !sys_push(m, out, parts->args[k], kan_closure(m, VAL_PLAM, CLOS_SYS_UNGLUE, 0, 2, tube, type, NULL)))
      return 0;
  }
  return 1;
}

/* hcomp at Glue A phi sys (S3c item 11, CCHM): glue [phi_k -> hcomp T_k
   psi u u0] a1, with a1 = hcomp A (psi \/ phi) [psi -> unglue (u j), phi_k
   -> witness e_k (hfill T_k psi u u0 j)] (unglue u0). One branch for each
   conjunction phi_k of each key of the Glue system (sys_split), as
   transp_glue. T_k, e_k, psi, u and u0 are restricted to phi_k (on_conj)
   before the hcomp and the hfill in T_k. */
static const Value *hcomp_glue(Machine *m, const Value *ty, const Value *phi, const Value *sys, const Value *base) {
  const Value *gs = ty->args[2] == NULL ? NULL : sys_split(m, ty->args[2]);
  ValBuf sys_a = {0};
  const Value **sg;
  const Value *pack;
  const Value *sys_k;
  const Value *base_k;
  const Value *phi_k;
  const IConj *c;
  const Value *ga[3];
  uint32_t k;
  if (gs == NULL || !sys_unglue(m, &sys_a, ty, sys))
    return NULL;
  sg = arena_alloc(m->arena, ((size_t)gs->argc + 1u) * sizeof *sg);
  if (sg == NULL)
    return oom(m);
  for (k = 0; k + 1u < gs->argc; k += 2u) {
    c = &gs->args[k]->conj[0];
    pack = on_conj(m, gs->args[k + 1u], c, 0);
    phi_k = on_conj(m, phi, c, 0);
    sys_k = on_conj(m, sys, c, 0);
    base_k = on_conj(m, base, c, 0);
    if (pack == NULL || phi_k == NULL || sys_k == NULL || base_k == NULL)
      return NULL;
    pack = line_at(m, pack, val_iend(m, 1));
    if (pack == NULL)
      return NULL;
    if (!sys_push(m, &sys_a, gs->args[k], kan_closure4(m, VAL_PLAM, CLOS_GLUE_HFILL, 0, 4, pack, phi_k, sys_k, base_k)))
      return NULL;
    sg[k] = gs->args[k];
    sg[k + 1u] = constant_line(m, hcomp(m, sigma_part(m, pack, 0), phi_k, sys_k, base_k));
    if (sg[k + 1u] == NULL)
      return NULL;
  }
  ga[0] = ty->args[1];
  ga[1] = system_value(m, sg, gs->argc);
  ga[2] = hcomp(m, ty->args[0], face_join(m, phi, ty->args[1]), sys_finish(m, &sys_a), unglue_value(m, ty, base));
  if (ga[1] == NULL || ga[2] == NULL)
    return NULL;
  /* The cap is SYS and not one value: each key of phi has its own tube. */
  return glue_elem_cap(m, ga, sys);
}

/* transp at Glue (S3b item 8, CCHM as cubicaltt compGlue). */

/* forall i. PHI, with i the variable at LEVEL: the conjunctions of the
   face PHI that have no literal of LEVEL. */
static const Value *ival_forall(Machine *m, const Value *phi, uint32_t level) {
  IConj *cs;
  uint32_t i;
  uint32_t j;
  uint32_t k = 0;
  int has;
  if (!ival_ok(m, phi))
    return NULL;
  cs = arena_alloc(m->arena, ((size_t)phi->conj_count + 1u) * sizeof *cs);
  if (cs == NULL)
    return oom(m);
  for (i = 0; i < phi->conj_count; i++) {
    has = 0;
    for (j = 0; j < phi->conj[i].count; j++)
      has = has || (phi->conj[i].lits[j] >> 1u) == level;
    if (!has)
      cs[k++] = phi->conj[i];
  }
  return face_norm(m, ival_make(m, cs, k));
}

/* The conjunction J of the face PHI, as a face. If PHI is one conjunction,
   this is the same object. */
static const Value *face_part(Machine *m, const Value *phi, uint32_t j) {
  return phi->conj_count == 1u ? phi : ival_make(m, &phi->conj[j], 1);
}

/* SYS with one branch for each conjunction of each key, and the same data. A
   conjunction under a join is under one part of it, a disjunction is possibly
   not. Thus a test on single keys is complete only for a split key. If each
   key is one conjunction, this is SYS, the same object. A key with no
   conjunction is false, and its branch goes away: the callers read conj[0]. */
static const Value *sys_split(Machine *m, const Value *sys) {
  const Value **args;
  uint32_t j;
  uint32_t k;
  uint32_t n = 0;
  int split = 0;
  for (k = 0; k + 1u < sys->argc; k += 2u) {
    if (!ival_ok(m, sys->args[k]))
      return NULL;
    split = split || sys->args[k]->conj_count != 1u;
    n += 2u * sys->args[k]->conj_count;
  }
  if (!split)
    return sys;
  args = arena_alloc(m->arena, ((size_t)n + 1u) * sizeof *args);
  if (args == NULL)
    return oom(m);
  n = 0;
  for (k = 0; k + 1u < sys->argc; k += 2u)
    for (j = 0; j < sys->args[k]->conj_count; j++) {
      args[n] = face_part(m, sys->args[k], j);
      if (args[n] == NULL)
        return NULL;
      args[n + 1u] = sys->args[k + 1u];
      n += 2u;
    }
  return val_op(m, VAL_OP, OP_SYSTEM, 0, 0, args, n);
}

/* The interval term PHI with S in place of the variable at LEVEL. */
static const Value *ival_replace(Machine *m, const Value *phi, uint32_t level, const Value *s) {
  const Value *out = val_iend(m, 0);
  const Value *ns = ival_neg(m, s);
  const Value *t;
  uint32_t i;
  uint32_t j;
  uint32_t x;
  if (!ival_ok(m, phi) || ns == NULL)
    return NULL;
  for (i = 0; i < phi->conj_count && out != NULL; i++) {
    t = val_iend(m, 1);
    for (j = 0; j < phi->conj[i].count; j++) {
      x = phi->conj[i].lits[j];
      t = ival_meet(m, t, (x >> 1u) != level ? ival_lit(m, x) : (x & 1u) != 0 ? ns : s);
    }
    out = ival_join(m, out, t);
  }
  return out;
}

/* Substitution in a face also removes inconsistent conjunctions. */
static const Value *ival_subst(Machine *m, const Value *phi, uint32_t level, const Value *s) {
  return face_norm(m, ival_replace(m, phi, level, s));
}

static int ival_has(const Value *v, uint32_t level) {
  uint32_t i;
  uint32_t j;
  int has = 0;
  for (i = 0; i < v->conj_count; i++)
    for (j = 0; j < v->conj[i].count; j++)
      has = has || (v->conj[i].lits[j] >> 1u) == level;
  return has;
}

/* The part X of a line at the fresh LEVEL, as a line. LEVEL is bound here. */
static const Value *part_line(Machine *m, const Value *x, uint32_t level) {
  return kan_closure(m, VAL_PLAM, CLOS_PART, level, 1, x, NULL, NULL);
}

static const Value *val_isubst(Machine *m, const Value *v, uint32_t level, const Value *s);

/* The CLOS_PART K, ready for a substitution of S from outside: its bound level
   must not be in S, else S is captured. The new level must not be in S, not in
   K, and not the level that the caller replaces. A level from fresh_ivar is
   none of these while the count only grows and stays in KAN_FRESH_MASK. */
static const Value *part_open(Machine *m, const Value *k, const Value *s) {
  const Value *b;
  if (!ival_has(s, k->field))
    return k;
  if (m->fresh > KAN_FRESH_MASK)
    return internal(m, "no fresh level for a part");
  b = fresh_ivar(m);
  return b == NULL ? NULL : part_line(m, val_isubst(m, k->args[0], k->field, b), b->conj[0].lits[0] >> 1u);
}

/* ENV with val_isubst on each value, in *OUT. Returns 0 on an error. */
static int env_isubst(Machine *m, const Env *env, uint32_t level, const Value *s, const Env **out) {
  const Value **vals;
  const Env *e;
  uint32_t n = 0;
  uint32_t i;
  for (e = env; e != NULL; e = e->next)
    n++;
  vals = arena_alloc(m->arena, ((size_t)n + 1u) * sizeof *vals);
  if (vals == NULL) {
    oom(m);
    return 0;
  }
  for (e = env, i = 0; e != NULL; e = e->next, i++) {
    vals[i] = val_isubst(m, e->value, level, s);
    if (vals[i] == NULL)
      return 0;
  }
  *out = NULL;
  for (i = n; i > 0; i--) {
    *out = env_push(m, *out, vals[i - 1u]);
    if (*out == NULL)
      return 0;
  }
  return 1;
}

/* V with S for the interval variable at LEVEL in each interval value,
   argument and closure env (part_open). Nothing reduces: a system only
   drops its false keys. A NULL part (a PAPP end) stays NULL. */
static const Value *val_isubst(Machine *m, const Value *v, uint32_t level, const Value *s) {
  const Value **args;
  const Value *r;
  Value *out;
  uint32_t i;
  if (v == NULL || !ival_ok(m, s))
    return NULL;
  if (v->kind == VAL_PLAM && v->tag == CLOS_PART) {
    if (v->field == level)
      return v;
    v = part_open(m, v, s);
  }
  if (v == NULL || !spend(m, 1) || !enter(m))
    return NULL;
  r = v;
  switch (v->kind) {
  case VAL_IVAL:
    r = ival_replace(m, v, level, s);
    break;
  case VAL_UNIV:
  case VAL_NAT:
  case VAL_INT:
  case VAL_TEXT:
  case VAL_BYTES:
  case VAL_VAR:
    break;
  case VAL_OP:
  case VAL_STUCK:
  case VAL_LAM:
  case VAL_PLAM:
  case VAL_PI:
  case VAL_SIGMA:
  case VAL_PATHP:
  case VAL_APP:
  case VAL_PAPP:
    args = arena_alloc(m->arena, ((size_t)v->argc + 1u) * sizeof *args);
    out = arena_alloc(m->arena, sizeof *out);
    if (args == NULL || out == NULL) {
      m->depth--;
      return oom(m);
    }
    *out = *v;
    out->pat_prog = NULL;
    out->args = args;
    r = out;
    for (i = 0; i < v->argc && r != NULL; i++) {
      args[i] = v->args[i] == NULL ? NULL : val_isubst(m, v->args[i], level, s);
      r = v->args[i] != NULL && args[i] == NULL ? NULL : r;
    }
    out->dom = r == NULL || v->dom == NULL ? v->dom : val_isubst(m, v->dom, level, s);
    out->arg = r == NULL || v->arg == NULL ? v->arg : val_isubst(m, v->arg, level, s);
    r = (v->dom != NULL && out->dom == NULL) || (v->arg != NULL && out->arg == NULL) ? NULL : r;
    if (r != NULL && v->env != NULL && !env_isubst(m, v->env, level, s, &out->env))
      r = NULL;
    if (r != NULL && v->kind == VAL_OP && v->op == OP_SYSTEM)
      r = system_value(m, args, v->argc);
    break;
  }
  m->depth--;
  return r;
}

/* The results of ONE restriction: S for the interval variable at LEVEL. A
   value with its envs is a graph with sharing. A walk with no table visits a
   shared node one time for each path to it: 2^n visits for n nested beta
   steps. With the table each node is visited one time, and the copy has the
   sharing of the original.
   The key is the address of the node and 2 mark bits, because a node can have
   a result as a value, as a container (SHELL, see isubst_node) and as an env.
   LEVEL and S are in the table and are not arguments of the walk, so a result
   cannot serve a different restriction. A restriction that starts during a
   reduction (rebuild) has its own table.
   Why a table on the arena and not a mark in the node: a mark needs a field in
   each Value and a reset after each walk, and an inner restriction would
   overwrite it. The arena has the memory limit and the usual OOM fault. The
   first slots are in the struct, so a small walk takes no arena. The struct is
   a local variable of the restriction, so the table is dropped with it. */
enum { ON_FIRST = 32, ON_SHELL = 1, ON_ENV = 2 };

typedef struct {
  uintptr_t key;
  const void *out;
} OnSlot;

typedef struct {
  uint32_t level;
  const Value *s;
  OnSlot *at;
  size_t cap; /* a power of 2 */
  size_t n;
  OnSlot first[ON_FIRST];
} OnMemo;

static void on_open(OnMemo *t, uint32_t level, const Value *s) {
  memset(t, 0, sizeof *t);
  t->level = level;
  t->s = s;
  t->at = t->first;
  t->cap = ON_FIRST;
}

/* The slot of KEY in the CAP slots AT, or the free slot for it. */
static OnSlot *on_slot(OnSlot *at, size_t cap, uintptr_t key) {
  size_t i = (size_t)(((uint64_t)key * 0x9E3779B97F4A7C15u) >> 32) & (cap - 1u);
  while (at[i].key != 0u && at[i].key != key)
    i = (i + 1u) & (cap - 1u);
  return &at[i];
}

/* OUT is the result for KEY. At most half of the slots are full. Returns 0
   after an OOM fault. */
static int on_put(Machine *m, OnMemo *t, uintptr_t key, const void *out) {
  OnSlot *at;
  size_t cap = t->cap * 2u;
  size_t i;
  if (2u * (t->n + 1u) > t->cap) {
    at = cap > SIZE_MAX / sizeof *at ? NULL : arena_alloc(m->arena, cap * sizeof *at);
    if (at == NULL) {
      oom(m);
      return 0;
    }
    memset(at, 0, cap * sizeof *at);
    for (i = 0; i < t->cap; i++)
      if (t->at[i].key != 0u)
        *on_slot(at, cap, t->at[i].key) = t->at[i];
    t->at = at;
    t->cap = cap;
  }
  at = on_slot(t->at, t->cap, key);
  t->n += at->key == 0u ? 1u : 0u;
  at->key = key;
  at->out = out;
  return 1;
}

static const Value *isubst_node(Machine *m, OnMemo *t, const Value *v, int shell);

/* A flat spine consumes fuel per cell but only one level of nesting.
   Stop at the first shared suffix already in the table. Rebuilding from
   the tail preserves unchanged cells and records every new suffix. */
static const Value *isubst_cons(Machine *m, OnMemo *t, const Value *xs) {
  ValBuf cells = {0};
  const Value *cell;
  const Value *head;
  const Value *tail;
  while (val_is(xs, OP_CONS)) {
    uintptr_t key = (uintptr_t)xs;
    if (on_slot(t->at, t->cap, key)->key == key)
      break;
    if (!spend(m, 1) || !buf_push(m, &cells, xs))
      return NULL;
    xs = xs->args[1];
  }
  tail = isubst_node(m, t, xs, 0);
  while (cells.count != 0u && tail != NULL) {
    cell = cells.items[--cells.count];
    head = isubst_node(m, t, cell->args[0], 0);
    if (head == NULL)
      return NULL;
    tail = head == cell->args[0] && tail == cell->args[1] ? cell
      : make(m, VAL_OP, OP_CONS, cell->inst, 2, head, tail, NULL);
    if (tail == NULL || !on_put(m, t, (uintptr_t)cell, tail))
      return NULL;
  }
  return tail;
}

/* ENV with isubst_node on each value, in *OUT. An env with no change stays
   the same pointer. Returns 0 on an error. */
static int env_eval_isubst(Machine *m, OnMemo *t, const Env *env, const Env **out) {
  const uintptr_t key = (uintptr_t)env | (uintptr_t)ON_ENV;
  const OnSlot *slot = on_slot(t->at, t->cap, key);
  const Env *rest = NULL;
  const Value *x;
  *out = NULL;
  if (env == NULL)
    return 1;
  if (slot->key == key) {
    *out = slot->out;
    return 1;
  }
  if (!env_eval_isubst(m, t, env->next, &rest))
    return 0;
  x = isubst_node(m, t, env->value, 0);
  if (x == NULL)
    return 0;
  *out = x == env->value && rest == env->next ? env : env_push(m, rest, x);
  return *out != NULL && on_put(m, t, key, *out);
}

/* V with the new parts ARGS, DOM, ARG and ENV. */
static const Value *copy_with(Machine *m, const Value *v, const Value *const *args, const Value *dom, const Value *arg, const Env *env) {
  Value *out = arena_alloc(m->arena, sizeof *out);
  if (out == NULL)
    return oom(m);
  *out = *v;
  out->pat_prog = NULL;
  out->args = args;
  out->dom = dom;
  out->arg = arg;
  out->env = env;
  return out;
}

/* V from its new parts, by the rules of the evaluator. */
static const Value *rebuild(Machine *m, const Value *v, const Value *const *a, const Value *dom, const Value *arg, const Env *env) {
  switch (v->kind) {
  case VAL_APP:
    return apply_value(m, dom, arg);
  case VAL_PAPP:
    if (dom->kind != VAL_PLAM && (v->argc != 2u || a[0] == NULL || a[1] == NULL))
      return copy_with(m, v, a, dom, arg, env);
    return path_apply(m, dom, arg, v->argc == 2u ? a[0] : NULL, v->argc == 2u ? a[1] : NULL);
  case VAL_OP:
  case VAL_STUCK:
    /* A frame of a script queue (script_bind_concat) is data, not a call: it
       has 3 args. A stuck scriptBind is a VAL_STUCK with 4 args. */
    if (v->kind == VAL_OP && v->op == OP_SCRIPT_BIND)
      return copy_with(m, v, a, dom, arg, env);
    if (v->kind == VAL_OP && v->op == OP_GLUE_ELEM && dom != NULL)
      return glue_elem_cap(m, a, dom);
    return v->op == OP_SYSTEM ? system_value(m, a, v->argc) : reduce_op(m, v->op, v->inst, v->field, a, v->argc);
  case VAL_UNIV:
  case VAL_NAT:
  case VAL_INT:
  case VAL_TEXT:
  case VAL_BYTES:
  case VAL_VAR:
  case VAL_IVAL:
    return v;
  case VAL_LAM:
  case VAL_PLAM:
  case VAL_PI:
  case VAL_SIGMA:
  case VAL_PATHP:
    return copy_with(m, v, a, dom, arg, env);
  }
  return internal(m, "an unknown value");
}

/* 1 when the closure V reads the fields of its argument I: the Glue type of
   CLOS_SYS_UNGLUE, the stuck fold or elim of the 3 fold closures, and the
   constructor of CLOS_FOLD_FACE and CLOS_FAMILY_FIELD. */
static int shell_arg(const Value *v, uint32_t i) {
  if (v->kind != VAL_PLAM && v->kind != VAL_LAM)
    return 0;
  return (v->tag == CLOS_SYS_UNGLUE && i == 1u)
      || (v->tag == CLOS_SYS_FOLD && i == 1u)
      || (v->tag == CLOS_FOLD_PATH && i == 3u)
      || (v->tag == CLOS_FOLD_FACE && (i == 0u || i == 2u))
      || (v->tag == CLOS_FAMILY_FIELD && i == 1u);
}

/* V with S for the interval variable at LEVEL (the two are in T), evaluated
   again on each path to that variable. A part without the variable stays the
   same pointer. With SHELL, V is a container: its parts change, and the node
   is a copy that does not reduce, because a closure reads its fields. */
static const Value *isubst_node(Machine *m, OnMemo *t, const Value *v, int shell) {
  const uint32_t level = t->level;
  const Value *s = t->s;
  const uintptr_t key = (uintptr_t)v | (shell ? (uintptr_t)ON_SHELL : 0u);
  const OnSlot *slot = on_slot(t->at, t->cap, key);
  const Value **args = NULL;
  const Value *dom;
  const Value *arg;
  const Value *x;
  const Value *r = NULL;
  const Env *env = NULL;
  uint32_t i;
  uint32_t k;
  int ok = 1;
  if (v == NULL)
    return NULL;
  if (slot->key == key)
    return slot->out;
  if (!shell && val_is(v, OP_CONS)) {
    if (!enter(m))
      return NULL;
    r = isubst_cons(m, t, v);
    m->depth--;
    return r;
  }
  if (v->kind == VAL_PLAM && v->tag == CLOS_PART) {
    if (v->field == level)
      return v;
    v = part_open(m, v, s);
  }
  if (v == NULL || !spend(m, 1) || !enter(m))
    return NULL;
  if (v->kind == VAL_IVAL) {
    m->depth--;
    if (!ival_has(v, level))
      return v;
    r = ival_replace(m, v, level, s);
    return r != NULL && on_put(m, t, key, r) ? r : NULL;
  }
  for (i = 0; i < v->argc && ok; i++) {
    x = v->args[i] == NULL ? NULL : isubst_node(m, t, v->args[i], shell_arg(v, i));
    ok = v->args[i] == NULL || x != NULL;
    if (ok && args == NULL && x != v->args[i]) {
      args = arena_alloc(m->arena, (size_t)v->argc * sizeof *args);
      ok = args != NULL || oom(m) != NULL;
      for (k = 0; k < i && ok; k++)
        args[k] = v->args[k];
    }
    if (ok && args != NULL)
      args[i] = x;
  }
  dom = !ok || v->dom == NULL ? NULL : isubst_node(m, t, v->dom, 0);
  ok = ok && (v->dom == NULL || dom != NULL);
  arg = !ok || v->arg == NULL ? NULL : isubst_node(m, t, v->arg, 0);
  ok = ok && (v->arg == NULL || arg != NULL);
  ok = ok && env_eval_isubst(m, t, v->env, &env);
  if (ok)
    r = args == NULL && dom == v->dom && arg == v->arg && env == v->env ? v
      : shell ? copy_with(m, v, args == NULL ? v->args : args, dom, arg, env)
      : rebuild(m, v, args == NULL ? v->args : args, dom, arg, env);
  m->depth--;
  /* A leaf that stays the same has no entry: a visit costs no more than a
     search. */
  if (r == v && v->argc == 0u && v->dom == NULL && v->arg == NULL && v->env == NULL)
    return r;
  return r != NULL && on_put(m, t, key, r) ? r : NULL;
}

/* V with S for the interval variable at LEVEL, evaluated again (isubst_node).
   NULL for a NULL V or S. */
static const Value *eval_isubst(Machine *m, const Value *v, uint32_t level, const Value *s) {
  OnMemo t;
  if (v == NULL || !ival_ok(m, s))
    return NULL;
  on_open(&t, level, s);
  return isubst_node(m, &t, v, 0);
}

/* V on the conjunction C: each variable of C becomes i1, or i0 when it is
   negated, and V is evaluated again. An empty C gives V. With SHELL, V is a
   container (see isubst_node). */
static const Value *on_conj(Machine *m, const Value *v, const IConj *c, int shell) {
  OnMemo t;
  const Value *end;
  uint32_t j;
  for (j = 0; j < c->count && v != NULL; j++) {
    end = val_iend(m, (c->lits[j] & 1u) == 0u);
    if (end == NULL)
      return NULL;
    on_open(&t, c->lits[j] >> 1u, end);
    v = isubst_node(m, &t, v, shell);
  }
  return v;
}

/* ENV on the conjunction C, in *OUT: each value of ENV as in on_conj.
   env_face changes only the interval values. A value from a beta step was
   evaluated with the variables of C open, and it must change too. Returns 0
   on an error. */
static int env_conj(Machine *m, const Env *env, const IConj *c, const Env **out) {
  const Env *e = env;
  const Env *r = env;
  const Value *end;
  OnMemo t;
  uint32_t j;
  *out = NULL;
  for (j = 0; j < c->count; j++) {
    end = val_iend(m, (c->lits[j] & 1u) == 0u);
    if (end == NULL)
      return 0;
    on_open(&t, c->lits[j] >> 1u, end);
    if (!env_eval_isubst(m, &t, e, &r))
      return 0;
    e = r;
  }
  *out = e;
  return 1;
}

/* The value of the domain library def NAME (the global lookup of R3 (a)). */
static const Value *domain_def(Machine *m, const char *name) {
  uint32_t i;
  for (i = 0; i < m->def_count; i++)
    if (m->defs[i].name != NULL && strcmp(m->defs[i].name, name) == 0)
      return def_value(m, i);
  return internal(m, "a Kan rule that needs a domain library def that is not there");
}

/* fiber T A f y of the domain library. */
static const Value *fiber_type(Machine *m, const Value *t, const Value *a, const Value *f, const Value *y) {
  return apply_value(m, apply_value(m, apply_value(m, apply_value(m, domain_def(m, "fiber"), t), a), f), y);
}

/* hcomp in the universe (S3c item 12, CCHM): hcomp (Type 0) psi [k -> A j]
   A0 = Glue A0 psi [k -> pack (A i1) e], with e = transpBack (fun j =>
   Equiv (A i1) (A j)) i0 (idEquiv (A i1)), from the end of the tube to its
   base (Dedekind D2: no reversed line). A key that is i0 has no branch. */
static const Value *hcomp_univ(Machine *m, const Value *phi, const Value *sys, const Value *base) {
  const Value **sg;
  const Value *t1;
  const Value *e;
  const Value *ga[3];
  uint32_t k;
  uint32_t n = 0;
  sg = arena_alloc(m->arena, ((size_t)sys->argc + 1u) * sizeof *sg);
  if (sg == NULL)
    return oom(m);
  for (k = 0; k + 1u < sys->argc; k += 2u)
    if (!ival_is_end(face_norm(m, sys->args[k]), 0)) {
      t1 = closure_apply(m, sys->args[k + 1u], val_iend(m, 1));
      e = t1 == NULL ? NULL : transport(m, KAN_BACK, kan_closure(m, VAL_PLAM, CLOS_EQUIV_LINE, 0, 2, sys->args[k + 1u], t1, NULL), val_iend(m, 0), apply_value(m, domain_def(m, "idEquiv"), t1));
      sg[n] = sys->args[k];
      sg[n + 1u] = e == NULL ? NULL : constant_line(m, make(m, VAL_OP, OP_PACK, 0, 2, t1, e, NULL));
      if (sg[n + 1u] == NULL)
        return NULL;
      n += 2u;
    }
  ga[0] = base;
  ga[1] = phi;
  ga[2] = system_value(m, sg, n);
  if (ga[2] == NULL)
    return NULL;
  return reduce_glue(m, ga, 3);
}

/* The transport of U0 along the T line TK in direction D with the face PSI,
   with each part restricted to the conjunction C first. */
static const Value *fill_on(Machine *m, KanDir d, const Value *tk, const Value *psi, const Value *u0, const IConj *c) {
  const Value *t = on_conj(m, tk, c, 0);
  const Value *p = on_conj(m, psi, c, 0);
  const Value *u = on_conj(m, u0, c, 0);
  return t == NULL || p == NULL || u == NULL ? NULL : transport(m, d, t, p, u);
}

/* transp L psi u0 with L(i) = Glue (A i) (phi i) sys(i). Branch k has the
   key key_k and delta_k = forall i. key_k. A key that is a disjunction gives
   one branch for each of its conjunctions (sys_split). The result is glue [key_l(i1)
   -> t1_l] a1, with t1_l and w_l from the fiber extension of branch l at
   i1, and a1 = hcomp (A i1) (phi i1 \/ psi) [key_l(i1) -> w_l @ j, psi ->
   a1'] a1'. The fiber path w_l goes from a1' to witness e_l t1_l. */
static const Value *transp_glue(Machine *m, KanDir d, const Value *line, const Value *psi, const Value *u0) {
  /* LEVEL is bound in each part below, thus it must not wrap (part_open). */
  const Value *fv = m->fresh > KAN_FRESH_MASK ? internal(m, "no fresh level for a part") : fresh_ivar(m);
  const Value *src;
  const Value *tgt;
  const Value *line_a;
  const Value *phi1;
  const Value *pack;
  const Value *w;
  const Value **tks;
  const Value *gf;
  const Value *gs;
  const Value *s1;
  const Value **dks;
  const Value **sg;
  const Value *ua[4];
  const Value *la[3];
  const Value *line_g;
  const Value *ga[3];
  const Value *delta = val_iend(m, 0);
  const Value *a0;
  const Value *a1p;
  const Value *a1;
  ValBuf sys_a = {0};
  ValBuf sys_r = {0};
  ValBuf sys_f = {0};
  ValBuf sys_cap = {0};
  const Value *base1;
  const Value *b;
  const Value *e;
  const Value *f;
  const Value *cl;
  const Value *center;
  const Value *contr;
  const Value *refl;
  const Value *y;
  const Value *refl_y;
  const Value *key;
  const Value *span;
  const Value *ext;
  const Value *t1;
  const Value *fill;
  const Value *cover;
  const Value *cap;
  const Value *u0_l;
  const Value *psi_l;
  const Value *tk;
  const IConj *c;
  uint32_t level;
  uint32_t k;
  uint32_t l;
  if (fv == NULL || delta == NULL)
    return NULL;
  level = fv->conj[0].lits[0] >> 1u;
  src = dir_source(m, d);
  tgt = dir_source(m, dir_opp(d));
  /* The only evaluation of the line. Never substitute in GF itself: a true key
     gives T. Each part has its own binder for LEVEL. */
  gf = src == NULL || tgt == NULL ? NULL : line_at(m, line, fv);
  if (gf == NULL)
    return NULL;
  if (!val_is(gf, OP_GLUE) || gf->argc != 3u)
    return internal(m, "a line that changes its type former");
  line_a = part_line(m, gf->args[0], level);
  base1 = eval_isubst(m, gf->args[0], level, tgt);
  phi1 = ival_subst(m, gf->args[1], level, tgt);
  s1 = eval_isubst(m, gf->args[2], level, tgt);
  ua[0] = eval_isubst(m, gf->args[0], level, src);
  ua[1] = ival_subst(m, gf->args[1], level, src);
  ua[2] = eval_isubst(m, gf->args[2], level, src);
  ua[3] = u0;
  if (line_a == NULL || base1 == NULL || phi1 == NULL || s1 == NULL || ua[0] == NULL || ua[1] == NULL || ua[2] == NULL)
    return NULL;
  /* Each branch k and l below has a face that is one conjunction. */
  s1 = sys_split(m, s1);
  gs = sys_split(m, gf->args[2]);
  if (s1 == NULL || gs == NULL)
    return NULL;
  dks = arena_alloc(m->arena, ((size_t)gs->argc + 1u) * sizeof *dks);
  tks = arena_alloc(m->arena, ((size_t)gs->argc + 1u) * sizeof *tks);
  sg = arena_alloc(m->arena, ((size_t)s1->argc + 1u) * sizeof *sg);
  if (dks == NULL || tks == NULL || sg == NULL)
    return oom(m);
  /* a0 = unglue u0 at the source end. */
  a0 = reduce_unglue(m, ua, 4);
  /* a1' = comp A (psi \/ delta) [psi -> unglue u0 at L(i), delta_k ->
     witness (e_k i) (fill_k i)] a0. No regularity, so the psi branch stays.
     On psi the type L(i) is constant, but its parts can change: under a true
     key L(i) is only T_k, and A(i) and e_k(i) can go along the line. Thus the
     psi branch is not the constant a0. On psi and delta_k it is
     witness (e_k i) u0, and fill_k is u0 there. sys_on restricts u0 and each
     part of the type to a conjunction of psi, and the type stays a container.
     The parts of each T fill are restricted to delta_k first. A delta_k that
     is not i0 is one conjunction, as key_k. */
  la[0] = line_a;
  la[1] = part_line(m, gf->args[1], level);
  la[2] = part_line(m, gf->args[2], level);
  cap = constant_line(m, u0);
  if (a0 == NULL || la[1] == NULL || la[2] == NULL || cap == NULL)
    return NULL;
  line_g = val_op(m, VAL_OP, OP_GLUE, 0, 0, la, 3);
  if (line_g == NULL)
    return NULL;
  if (!sys_on(m, &sys_a, psi, kan_closure(m, VAL_PLAM, CLOS_SYS_UNGLUE, 1, 2, cap, line_g, NULL)))
    return NULL;
  for (k = 0; k + 1u < gs->argc; k += 2u) {
    dks[k] = ival_forall(m, gs->args[k], level);
    if (dks[k] == NULL)
      return NULL;
    delta = face_join(m, delta, dks[k]);
    tks[k] = NULL;
    if (!ival_is_end(dks[k], 0)) {
      /* The branch data is in GS at k, also after sys_split: it
         puts the data next to each key. */
      c = &dks[k]->conj[0];
      pack = on_conj(m, gs->args[k + 1u], c, 0);
      u0_l = on_conj(m, u0, c, 0);
      psi_l = on_conj(m, psi, c, 0);
      if (pack == NULL || u0_l == NULL || psi_l == NULL)
        return NULL;
      pack = line_at(m, pack, val_iend(m, 1));
      tks[k] = part_line(m, sigma_part(m, pack, 0), level);
      w = part_line(m, sigma_part(m, sigma_part(m, pack, 1), 0), level);
      if (tks[k] == NULL || w == NULL)
        return NULL;
      if (!sys_push(m, &sys_a, dks[k], kan_closure4(m, VAL_PLAM, CLOS_GLUE_FILL, d, 4, tks[k], psi_l, u0_l, w)))
        return NULL;
    }
  }
  cover = face_join(m, psi, delta);
  a1p = comp_dir(m, d, line_a, cover, sys_finish(m, &sys_a), a0);
  if (a1p == NULL || cover == NULL)
    return NULL;
  refl = constant_line(m, a1p);
  /* One fiber extension for each branch l at the target end. The fiber does
     not go along the line, so its hcomp and the last hcomp are forward for
     each D. */
  if (!sys_on(m, &sys_r, psi, refl))
    return NULL;
  for (l = 0; l + 1u < s1->argc; l += 2u) {
    /* The rule has this branch in the context key_l. Thus each part goes to
       the conjunction key_l before a reduction: the branch, a1', u0, psi,
       the T lines, the faces and A(i1). */
    c = &s1->args[l]->conj[0];
    b = on_conj(m, s1->args[l + 1u], c, 0);
    y = on_conj(m, a1p, c, 0);
    u0_l = on_conj(m, u0, c, 0);
    psi_l = on_conj(m, psi, c, 0);
    if (b == NULL || y == NULL || u0_l == NULL || psi_l == NULL)
      return NULL;
    b = line_at(m, b, val_iend(m, 1));
    e = sigma_part(m, b, 1);
    f = sigma_part(m, e, 0);
    refl_y = constant_line(m, y);
    /* In the context key_l, a face that contains key_l is true, and the hcomp
       over a true face is the tube of that face at its end: the contraction
       at i1, so the pair of the tube. The center and the contraction are not
       necessary then. */
    k = 0;
    while (k + 1u < gs->argc && !face_implies(m, s1->args[l], dks[k]))
      k += 2u;
    if (k + 1u < gs->argc) {
      tk = on_conj(m, tks[k], c, 0);
      fill = tk == NULL ? NULL : transport(m, d, tk, psi_l, u0_l);
      if (fill == NULL)
        return NULL;
      ext = make(m, VAL_OP, OP_PACK, 0, 2, fill, refl_y, NULL);
    } else if (face_implies(m, s1->args[l], psi)) {
      ext = make(m, VAL_OP, OP_PACK, 0, 2, u0_l, refl_y, NULL);
    } else {
      cl = apply_value(m, sigma_part(m, e, 1), y);
      center = sigma_part(m, cl, 0);
      contr = sigma_part(m, cl, 1);
      /* The faces of the extension are the faces in the context key_l. There
         is one tube for each conjunction of psi (sys_on). Fill_k is
         calculated on key_l and delta_k. An empty face gives no tube. */
      /* sys_finish copies the pairs, so the next fiber can reuse the buffer. */
      sys_f.count = 0;
      if (!sys_on(m, &sys_f, psi_l, kan_closure(m, VAL_PLAM, CLOS_CONTR_AT, 0, 3, contr, make(m, VAL_OP, OP_PACK, 0, 2, u0_l, refl_y, NULL), center)))
        return NULL;
      for (k = 0; k + 1u < gs->argc; k += 2u) {
        key = on_conj(m, dks[k], c, 0);
        if (key == NULL)
          return NULL;
        if (!ival_is_end(key, 0)) {
          tk = on_conj(m, tks[k], c, 0);
          fill = tk == NULL ? NULL : fill_on(m, d, tk, psi_l, u0_l, &key->conj[0]);
          if (fill == NULL)
            return NULL;
          if (!sys_on(m, &sys_f, key, kan_closure(m, VAL_PLAM, CLOS_CONTR_AT, 0, 3, contr, make(m, VAL_OP, OP_PACK, 0, 2, fill, refl_y, NULL), center)))
            return NULL;
        }
      }
      span = on_conj(m, cover, c, 0);
      key = on_conj(m, base1, c, 0);
      if (span == NULL || key == NULL)
        return NULL;
      ext = hcomp(m, fiber_type(m, sigma_part(m, b, 0), key, f, y), span, sys_finish(m, &sys_f), center);
    }
    t1 = sigma_part(m, ext, 0);
    if (!sys_push(m, &sys_r, s1->args[l], kan_closure(m, VAL_PLAM, CLOS_PATH_AT, 0, 3, sigma_part(m, ext, 1), y, apply_value(m, f, t1))))
      return NULL;
    sg[l] = s1->args[l];
    sg[l + 1u] = constant_line(m, t1);
    if (sg[l + 1u] == NULL)
      return NULL;
  }
  a1 = hcomp(m, base1, face_join(m, phi1, psi), sys_finish(m, &sys_r), a1p);
  ga[0] = phi1;
  ga[1] = system_value(m, sg, s1->argc);
  ga[2] = a1;
  /* The cap is rule 1 of transport: u0 on psi. */
  if (a1 == NULL || ga[1] == NULL || !sys_on(m, &sys_cap, psi, cap))
    return NULL;
  cap = sys_finish(m, &sys_cap);
  return cap == NULL ? NULL : glue_elem_cap(m, ga, cap);
}

static const Value *reduce_op(Machine *m, Op op, uint32_t inst, uint32_t field, const Value *const *a, uint32_t n) {
  if (!arity_ok(m, op, inst, n))
    return internal(m, "an operation with the wrong number of arguments");
  switch (op) {
  case OP_NAT:
  case OP_FIN:
  case OP_FLAG:
  case OP_UNIT:
  case OP_PROD:
  case OP_SUM:
  case OP_OPTION:
  case OP_LIST:
  case OP_INTERVAL:
  case OP_FAMILY:
  case OP_UNIT_VAL:
  case OP_FLAG_YES:
  case OP_FLAG_NO:
  case OP_PAIR:
  case OP_INL:
  case OP_INR:
  case OP_NONE:
  case OP_SOME:
  case OP_NIL:
  case OP_CONS:
  case OP_PACK:
  case OP_KMAP:
  case OP_KMAP_OF:
  case OP_GMAP:
  case OP_GMAP_OF:
  case OP_NONZERO:
  case OP_ADD_FITS:
  case OP_MUL_FITS:
  case OP_FITS:
  case OP_BOOL:
  case OP_BOOL_TRUE:
  case OP_BOOL_FALSE:
  case OP_INT:
  case OP_TEXT:
  case OP_BYTES:
  case OP_PATTERN:
  case OP_PAT_NOTHING:
  case OP_PAT_EMPTY:
  case OP_PAT_LITERAL:
  case OP_PAT_ANY_CHAR:
  case OP_PAT_NOT_NEWLINE:
  case OP_PAT_DIGIT:
  case OP_PAT_LETTER:
  case OP_PAT_WHITESPACE:
  case OP_PAT_WORD_CHAR:
  case OP_PAT_ONE_OF:
  case OP_PAT_IN_RANGE:
  case OP_PAT_ANY_CHAR_EXCEPT:
  case OP_PAT_THEN:
  case OP_PAT_OR:
  case OP_PAT_ZERO_OR_MORE:
  case OP_PAT_ONE_OR_MORE:
  case OP_PAT_OPTIONAL:
  case OP_PAT_EXACTLY:
  case OP_PAT_AT_LEAST:
  case OP_PAT_BETWEEN:
  case OP_PAT_ZERO_OR_MORE_FEWEST:
  case OP_PAT_ONE_OR_MORE_FEWEST:
  case OP_PAT_OPTIONAL_FEWEST:
  case OP_PAT_AT_LEAST_FEWEST:
  case OP_PAT_BETWEEN_FEWEST:
  case OP_PAT_TEXT_START:
  case OP_PAT_TEXT_END:
  case OP_PAT_LINE_START:
  case OP_PAT_LINE_END:
  case OP_PAT_WORD_BOUNDARY:
  case OP_PAT_NOT_WORD_BOUNDARY:
  case OP_PAT_AHEAD:
  case OP_PAT_NOT_AHEAD:
  case OP_PAT_BEHIND:
  case OP_PAT_NOT_BEHIND:
  case OP_PAT_IGNORE_CASE:
  case OP_PAT_THEN_SKIP:
  case OP_PAT_SKIP_THEN:
  case OP_PAT_PURE:
  case OP_PAT_MAP:
  case OP_PAT_MATCHED:
  case OP_PAT_SPAN:
  case OP_FOUND:
  case OP_FOUND_OF:
  case OP_PIECE:
  case OP_PIECE_GAP:
  case OP_PIECE_HIT:
  case OP_SHA256_DIGEST:
  case OP_SHA256_OF:
  case OP_JSON:
  case OP_JSON_DEC_OF:
  case OP_JSON_NULL:
  case OP_JSON_BOOL:
  case OP_JSON_INT:
  case OP_JSON_TEXT:
  case OP_JSON_ARRAY:
  case OP_JSON_OBJECT:
  case OP_FS_PATH:
  case OP_FS_PATH_OF:
  case OP_UTC_TIME:
  case OP_UTC_TIME_OF:
  case OP_INSTANT:
  case OP_INSTANT_OF:
  case OP_DURATION:
  case OP_DURATION_OF:
  case OP_EXIT_CODE:
  case OP_EXIT_CODE_OF:
  case OP_FS_STAT:
  case OP_FS_STAT_OF:
  case OP_CMD_SPEC:
  case OP_CMD_SPEC_OF:
  case OP_HTTP_REQ:
  case OP_HTTP_REQ_OF:
  case OP_HTTP_RESP:
  case OP_HTTP_RESP_OF:
  case OP_TRUST_ANCHORS:
  case OP_TRUST_ANCHORS_OF:
    return val_op(m, VAL_OP, op, inst, field, a, n);
  case OP_CTOR:
    return reduce_ctor(m, inst, field, a, n);
  case OP_SYSTEM:
    return system_value(m, a, n);
  case OP_KMAP_GET:
    return ops_kmap_get(m, a, n);
  case OP_KMAP_SET:
    return ops_kmap_set(m, a, n);
  case OP_FIRST:
    return reduce_part(m, op, a, n, OP_PAIR, 0);
  case OP_SECOND:
    return reduce_part(m, op, a, n, OP_PAIR, 1);
  case OP_WITNESS:
    return reduce_part(m, op, a, n, OP_PACK, 0);
  case OP_PAYLOAD:
    return reduce_part(m, op, a, n, OP_PACK, 1);
  case OP_EITHER:
    return reduce_either(m, a, n);
  case OP_OPTION_ELIM:
    return reduce_option(m, a, n);
  case OP_ELIM:
    return reduce_elim(m, inst, field, a, n);
  case OP_PURE:
    return reduce_pure(m, inst, a[0]);
  case OP_MAP:
    return reduce_map(m, inst, a, n);
  case OP_BIND:
    return reduce_bind(m, inst, a, n);
  case OP_FOLD_NAT:
    return reduce_fold_nat(m, a, n);
  case OP_FOLD_LIST:
    return reduce_fold_list(m, a);
  case OP_FOLD_FAMILY:
    return fold_family(m, inst, a, n - 2u, a[n - 1u]);
  case OP_UNFOLD:
    return reduce_unfold(m, a, n);
  case OP_FILTER:
    return reduce_filter(m, inst, a, n);
  case OP_NAT_ADD:
  case OP_NAT_MUL:
    return nat_arith(m, op, a, n);
  case OP_ADD_FITS_OF:
  case OP_MUL_FITS_OF:
    return fits_of(m, op, a, n);
  case OP_NAT_SUB:
    return nat_sub(m, a, n);
  case OP_FIN_ADD:
    return fin_add(m, a, n);
  case OP_FIN_NEG:
    return fin_neg(m, a, n);
  case OP_FIN_CASE:
    return fin_case(m, a, n);
  case OP_NAT_EQ:
  case OP_NAT_LE:
    return nat_test(m, op, a, n);
  case OP_NAT_DIV:
  case OP_NAT_MOD:
    return nat_divmod(m, op, a, n);
  case OP_NONZERO_OF:
    return nonzero_of(m, a, n);
  case OP_NONZERO_VALUE:
    return nonzero_value(m, a, n);
  case OP_FM_LEN:
    return fm_len(m, a, n);
  case OP_FLAG_IF:
    return reduce_flag_if(m, a, n);
  case OP_PROJ:
    return reduce_proj(m, inst, field, a, n);
  case OP_TRANSP:
    return transp(m, a[0], a[1], a[2]);
  case OP_TRANSP_BACK:
    return transport(m, KAN_BACK, a[0], a[1], a[2]);
  case OP_HCOMP:
    return hcomp(m, a[0], a[1], a[2], a[3]);
  case OP_GLUE:
    return reduce_glue(m, a, n);
  case OP_GLUE_ELEM:
    return reduce_glue_elem(m, a, n);
  case OP_UNGLUE:
    return reduce_unglue(m, a, n);
  case OP_BOOL_NOT:
    return ops_bool_not(m, a, n);
  case OP_BOOL_AND:
    return ops_bool_and(m, a, n);
  case OP_BOOL_OR:
    return ops_bool_or(m, a, n);
  case OP_BOOL_EQ:
    return ops_bool_eq(m, a, n);
  case OP_BOOL_IF:
    return ops_bool_if(m, a, n);
  case OP_INT_NEG:
    return reduce_int_neg(m, a, n);
  case OP_INT_ADD:
  case OP_INT_SUB:
  case OP_INT_MUL:
    return reduce_int_bin(m, op, a, n);
  case OP_INT_EQ:
  case OP_INT_LT:
  case OP_INT_LE:
    return reduce_int_cmp(m, op, a, n);
  case OP_INT_DIVMOD:
    return reduce_int_divmod(m, a, n);
  case OP_NAT_TO_INT:
    return reduce_nat_to_int(m, a, n);
  case OP_INT_TO_NAT:
    return reduce_int_to_nat(m, a, n);
  case OP_LIST_LEN:
    return ops_list_len(m, a, n);
  case OP_LIST_APPEND:
    return ops_list_append(m, a, n);
  case OP_LIST_GET:
    return ops_list_get(m, a, n);
  case OP_MAP_INSERT:
    return ops_map_insert(m, a, n);
  case OP_MAP_DELETE:
    return ops_map_delete(m, a, n);
  case OP_MAP_LOOKUP:
    return ops_map_lookup(m, a, n);
  case OP_MAP_FOLD:
    return ops_map_fold(m, a, n);
  case OP_MAP_SIZE:
    return ops_map_size(m, a, n);
  case OP_BYTES_LEN:
  case OP_TEXT_LEN:
  case OP_TEXT_BYTE_LEN:
    return ops_text_len(m, op, a, n);
  case OP_BYTES_SLICE:
  case OP_TEXT_SLICE:
    return ops_text_slice(m, op, a, n);
  case OP_BYTES_CONCAT:
  case OP_TEXT_CONCAT:
    return ops_text_concat(m, op, a, n);
  case OP_BYTES_EQ:
  case OP_BYTES_LT:
  case OP_TEXT_EQ:
  case OP_TEXT_LT:
  case OP_TEXT_STARTS_WITH:
  case OP_TEXT_ENDS_WITH:
    return ops_text_test(m, op, a, n);
  case OP_TEXT_TO_BYTES:
  case OP_BYTES_TO_TEXT:
  case OP_BYTES_UTF8_ERROR:
    return ops_text_bytes(m, op, a, n);
  case OP_TEXT_TRIM:
  case OP_TEXT_UPPER:
  case OP_TEXT_LOWER:
    return ops_text_map(m, op, a, n);
  case OP_TEXT_FIND:
    return ops_text_find(m, a, n);
  case OP_TEXT_REPLACE:
    return ops_text_replace(m, a, n);
  case OP_TEXT_SPLIT:
    return ops_text_split(m, a, n);
  case OP_TEXT_LINES:
    return ops_text_lines(m, a, n);
  case OP_TEXT_JOIN:
    return ops_text_join(m, a, n);
  case OP_INT_TO_TEXT:
    return ops_int_to_text(m, a, n);
  case OP_TEXT_TO_INT:
    return ops_text_to_int(m, a, n);
  case OP_PAT_MATCH_WHOLE:
  case OP_PAT_MATCH_PREFIX:
  case OP_PAT_FIND:
  case OP_PAT_CONTAINS:
  case OP_PAT_SCAN:
  case OP_PAT_FIND_ALL:
  case OP_PAT_REPLACE_ALL:
  case OP_PAT_REPLACE_FIRST:
  case OP_PAT_SPLIT:
  case OP_PAT_COUNT:
    return reduce_pat_op(m, op, a, n);
  case OP_FOUND_START:
    return reduce_part(m, op, a, n, OP_FOUND_OF, 0);
  case OP_FOUND_END:
    return reduce_part(m, op, a, n, OP_FOUND_OF, 1);
  case OP_FOUND_VALUE:
    return reduce_part(m, op, a, n, OP_FOUND_OF, 2);
  case OP_FOLD_PIECE:
    return reduce_fold_piece(m, a, n);
  case OP_SHA256:
    return reduce_sha256(m, a, n);
  case OP_SHA256_TO_BYTES:
    return reduce_sha256_to_bytes(m, a, n);
  case OP_HEX_ENCODE:
    return reduce_hex_encode(m, a, n);
  case OP_HEX_DECODE:
    return reduce_hex_decode(m, a, n);
  case OP_BASE64_ENCODE:
    return reduce_base64_encode(m, a, n);
  case OP_BASE64_DECODE:
    return reduce_base64_decode(m, a, n);
  case OP_JSON_DECIMAL:
    return reduce_json_decimal(m, a, n);
  case OP_JSON_IS_NULL:
  case OP_JSON_AS_BOOL:
  case OP_JSON_AS_INT:
  case OP_JSON_AS_DECIMAL:
  case OP_JSON_AS_TEXT:
  case OP_JSON_AS_ARRAY:
  case OP_JSON_AS_OBJECT:
    return reduce_json_accessor(m, op, a, n);
  case OP_JSON_FIELD:
    return reduce_json_field(m, a, n);
  case OP_JSON_INDEX:
    return reduce_json_index(m, a, n);
  case OP_JSON_DECODE:
    return reduce_json_decode(m, a, n);
  case OP_JSON_ERROR:
    return reduce_json_error(m, a, n);
  case OP_JSON_PRINT:
    return reduce_json_print(m, a, n);
  case OP_FS_PATH_MAKE:
    return reduce_fs_path_make(m, a, n);
  case OP_FS_PATH_BYTES:
    return reduce_fs_path_bytes(m, a, n);
  case OP_UTC_TIME_MICROS:
    return reduce_utc_time_micros(m, a, n);
  case OP_UTC_TIME_OF_MICROS:
    return reduce_utc_time_of_micros(m, a, n);
  case OP_FORMAT_ISO8601:
    return reduce_format_iso8601(m, a, n);
  case OP_ISO8601_PARSE:
    return reduce_iso8601_parse(m, a, n);
  case OP_INSTANT_SINCE:
    return reduce_instant_since(m, a, n);
  case OP_DURATION_OF_NANOS:
    return reduce_duration_of_nanos(m, a, n);
  case OP_DURATION_NANOS:
    return reduce_duration_nanos(m, a, n);
  case OP_EXIT_CODE_CLAMP:
    return reduce_exit_code_clamp(m, a, n);
  case OP_EXIT_CODE_NAT:
    return reduce_exit_code_nat(m, a, n);
  case OP_SCRIPT_BIND:
    return reduce_script_bind(m, a, n);
  case OP_FS_PATH_JOIN:
    return reduce_fs_path_join(m, a, n);
  case OP_FS_PATH_PARENT:
    return reduce_fs_path_parent(m, a, n);
  case OP_FS_PATH_NAME:
    return reduce_fs_path_name(m, a, n);
  case OP_FS_PATH_EXT:
    return reduce_fs_path_ext(m, a, n);
  case OP_FS_GLOB_MATCH:
    return reduce_fs_glob_match(m, a, n);
  case OP_FS_STAT_KIND_CODE:
    return reduce_fs_stat_field(m, op, 0u, a, n);
  case OP_FS_STAT_SIZE:
    return reduce_fs_stat_field(m, op, 1u, a, n);
  case OP_FS_STAT_MODIFIED:
    return reduce_fs_stat_field(m, op, 2u, a, n);
  case OP_FS_STAT_MODE:
    return reduce_fs_stat_field(m, op, 3u, a, n);
  case OP_CMD_SPEC_MAKE:
    return reduce_cmd_spec_make(m, a, n);
  case OP_CMD_WITH_CWD:
    return reduce_cmd_with_cwd(m, a, n);
  case OP_CMD_WITH_ENV:
    return reduce_cmd_with_env(m, a, n);
  case OP_CMD_CLEAR_ENV:
    return reduce_cmd_clear_env(m, a, n);
  case OP_HTTP_REQ_MAKE:
    return reduce_http_req_make(m, a, n);
  case OP_HTTP_WITH_HEADER:
    return reduce_http_with_header(m, a, n);
  case OP_HTTP_RESP_STATUS:
    return reduce_http_resp_status(m, a, n);
  case OP_HTTP_RESP_HEADER:
    return reduce_http_resp_header(m, a, n);
  case OP_HTTP_RESP_BODY:
    return reduce_http_resp_body(m, a, n);
  case OP_TRUST_PEM_PARSE:
    return reduce_trust_pem_parse(m, a, n);
  case OP_TRUST_ANCHORS_COUNT:
    return reduce_trust_anchors_count(m, a, n);
  case OP_BYTES_DOT_I16:
    return ops_bytes_dot_i16(m, a, n);
  }
  return internal(m, "an unknown operation");
}

/* The system C in ENV. A body has its type only on the face of its key.
   Thus it is evaluated there: one branch for each conjunction of the key,
   with ENV restricted to that conjunction. A closure of the body keeps the
   restricted ENV. An i0 key gives no branch, and its body is not evaluated.
   An i1 key has one empty conjunction, and ENV does not change. NULL is
   always a fault, not a system with fewer branches. */
static const Value *eval_system(Machine *m, const Env *env, const Core *c) {
  ValBuf out = {0};
  const Value *key;
  const Value *body;
  const Env *on;
  uint32_t i;
  uint32_t j;
  for (i = 0; i + 1u < c->argc; i += 2u) {
    key = face_norm(m, eval_core(m, env, c->args[i]));
    if (key == NULL)
      return NULL;
    for (j = 0; j < key->conj_count; j++) {
      if (!env_conj(m, env, &key->conj[j], &on))
        return NULL;
      body = eval_core(m, on, c->args[i + 1u]);
      if (!sys_push(m, &out, face_part(m, key, j), body))
        return NULL;
    }
  }
  return sys_finish(m, &out);
}

static const Value *eval_op(Machine *m, const Env *env, const Core *c) {
  const Value **args;
  uint32_t i;
  if (c->op == OP_SYSTEM)
    return eval_system(m, env, c);
  args = arena_alloc(m->arena, ((size_t)c->argc + 1u) * sizeof *args);
  if (args == NULL)
    return oom(m);
  for (i = 0; i < c->argc; i++) {
    args[i] = eval_core(m, env, c->args[i]);
    if (args[i] == NULL)
      return NULL;
    /* A finAll case at a literal: eval only the body of that literal. */
    if (i == 0 && c->op == OP_FIN_CASE && args[0]->kind == VAL_NAT)
      return args[0]->nat < c->argc - 1u ? eval_core(m, env, c->args[args[0]->nat + 1u]) : internal(m, "a Fin case on a value out of range");
  }
  /* Only quote_op emits a fourth argument for a glue element. Restore
     the Kan boundary before deciding which branch is now true. */
  if (c->op == OP_GLUE_ELEM && c->argc == 4u)
    return val_is(args[3], OP_SYSTEM) ? glue_elem_cap(m, args, args[3])
      : internal(m, "a quoted glue boundary is not a system");
  return reduce_op(m, c->op, c->inst, c->field, args, c->argc);
}

static const Value *eval_pathp(Machine *m, const Env *env, const Core *c) {
  const Value **ends = arena_alloc(m->arena, 2u * sizeof *ends);
  Value *v;
  if (ends == NULL)
    return oom(m);
  ends[0] = eval_core(m, env, c->args[0]);
  ends[1] = eval_core(m, env, c->args[1]);
  v = (Value *)val_closure(m, VAL_PLAM, c->name, NULL, env, c->b);
  if (ends[0] == NULL || ends[1] == NULL || v == NULL)
    return NULL;
  v->kind = VAL_PATHP;
  v->args = ends;
  v->argc = 2;
  return v;
}

static const Value *eval_inner(Machine *m, const Env *env, const Core *c) {
  switch (c->kind) {
  case CORE_VAR:
    return env_lookup(m, env, c->index);
  case CORE_GLOBAL:
    return def_value(m, c->index);
  case CORE_NAT:
    return val_nat(m, c->nat);
  case CORE_INT:
    return val_int(m, c->bigint);
  case CORE_TEXT:
    return val_text(m, c->bytes, c->byte_len);
  case CORE_BYTES:
    return val_bytes(m, c->bytes, c->byte_len);
  case CORE_UNIV:
    return val_univ(m, c->nat);
  case CORE_LAM:
    return val_closure(m, VAL_LAM, c->name, NULL, env, c->b);
  case CORE_PI:
    return val_closure(m, VAL_PI, c->name, eval_core(m, env, c->a), env, c->b);
  case CORE_SIGMA:
    return val_closure(m, VAL_SIGMA, c->name, eval_core(m, env, c->a), env, c->b);
  case CORE_APP:
    return apply_value(m, eval_core(m, env, c->a), eval_core(m, env, c->b));
  case CORE_OP:
    return eval_op(m, env, c);
  case CORE_PLAM:
    return val_closure(m, VAL_PLAM, c->name, NULL, env, c->b);
  case CORE_PATHP:
    return eval_pathp(m, env, c);
  case CORE_PAPP:
    return path_apply(m, eval_core(m, env, c->a), eval_core(m, env, c->b), eval_core(m, env, c->args[0]), eval_core(m, env, c->args[1]));
  case CORE_IZERO:
    return val_iend(m, 0);
  case CORE_IONE:
    return val_iend(m, 1);
  case CORE_INEG:
    return ival_neg(m, eval_core(m, env, c->a));
  case CORE_IMEET:
    return ival_meet(m, eval_core(m, env, c->a), eval_core(m, env, c->b));
  case CORE_IJOIN:
    return ival_join(m, eval_core(m, env, c->a), eval_core(m, env, c->b));
  }
  return internal(m, "an unknown core term");
}

const Value *eval_core(Machine *m, const Env *env, const Core *c) {
  const Value *v;
  if (c == NULL || !spend(m, 1) || !enter(m))
    return NULL;
  v = eval_inner(m, env, c);
  m->depth--;
  return v;
}

/* Eta: a function is equal to G when the two agree on a fresh variable. */
static int conv_fun(Machine *m, uint32_t level, const Value *a, const Value *b) {
  const Value *x = val_var(m, level);
  return conv_values(m, level + 1u, apply_value(m, a, x), apply_value(m, b, x));
}

static int conv_binder(Machine *m, uint32_t level, const Value *a, const Value *b) {
  const Value *x = val_var(m, level);
  return conv_values(m, level, a->dom, b->dom) && conv_values(m, level + 1u, closure_apply(m, a, x), closure_apply(m, b, x));
}

/* Path eta (R11): a path is equal to Q when the two agree at a fresh
   interval variable. A neutral Q there is a VAL_PAPP with no ends. */
static int conv_path(Machine *m, uint32_t level, const Value *a, const Value *b) {
  const Value *i = val_ivar(m, level);
  const Value *at_a = a->kind == VAL_PLAM ? closure_apply(m, a, i) : path_apply(m, a, i, NULL, NULL);
  const Value *at_b = b->kind == VAL_PLAM ? closure_apply(m, b, i) : path_apply(m, b, i, NULL, NULL);
  return conv_values(m, level + 1u, at_a, at_b);
}

/* Two path types: the lines at a fresh interval variable and both ends. */
static int conv_pathp(Machine *m, uint32_t level, const Value *a, const Value *b) {
  const Value *i = val_ivar(m, level);
  return conv_values(m, level, a->args[0], b->args[0]) && conv_values(m, level, a->args[1], b->args[1])
      && conv_values(m, level + 1u, closure_apply(m, a, i), closure_apply(m, b, i));
}

static int same_head(const Value *a, const Value *b) {
  return a->op == b->op && a->inst == b->inst && a->field == b->field && a->argc == b->argc;
}

/* Product and Sigma eta compare a pair with the projections of a neutral. */
static int conv_pair(Machine *m, uint32_t level, const Value *pair, const Value *neutral) {
  Op first = pair->op == OP_PAIR ? OP_FIRST : OP_WITNESS;
  Op second = pair->op == OP_PAIR ? OP_SECOND : OP_PAYLOAD;
  return conv_values(m, level, pair->args[0], make(m, VAL_STUCK, first, 0, 1, neutral, NULL, NULL))
      && conv_values(m, level, pair->args[1], make(m, VAL_STUCK, second, 0, 1, neutral, NULL, NULL));
}

/* 1 when a branch of the system B covers the face C, which is one
   conjunction: its key has a conjunction D with C <= D, and its value is equal
   to X on C. X is a value on C. The meet of C and D is C, so the two values are
   compared on the meet. After a fault, for example no memory or no fuel, the
   answer is 0 and no other branch is compared. */
static int conj_covered(Machine *m, uint32_t level, const Value *c, const Value *x, const Value *b) {
  uint32_t k;
  int hit = 0;
  if (c == NULL || x == NULL)
    return 0;
  for (k = 0; k + 1u < b->argc && !hit && !(m->diag != NULL && m->diag->set); k += 2u)
    hit = face_implies(m, c, b->args[k]) && conv_values(m, level, x, on_conj(m, b->args[k + 1u], &c->conj[0], 0));
  return hit;
}

/* 1 when B covers each conjunction of each key of A. The caller asks in both
   directions. A branch on C is a value ON C: two branches with different keys
   can be equal only on the meet of the keys, so they are not compared as they
   are.
   Why this accepts no false law when A and B are coherent (the branches of one
   system agree where their keys meet). Let C be a conjunction of A. The value
   of A on C is its branch on C. B has a D with C <= D, so B has a value on C,
   and by coherence it is the same for each such D: one D that agrees is
   sufficient. Thus A and B are equal on each C, and the face of A is below the
   face of B. The other direction gives the other half: the faces are equal,
   and A and B are equal on all of it. A conjunction below a join of
   conjunctions is below one of them (sys_split), so no cover by parts is lost.
   Where coherence is checked: for a system in a term, hcomp_overlap in check.c
   compares each two branches on the meet of their keys (SYSTEM_OVERLAP). For
   a system that a rule of this file makes, it is a property of the rule and
   nothing checks it here. */
static int conv_system(Machine *m, uint32_t level, const Value *a, const Value *b) {
  const Value *key;
  uint32_t i;
  uint32_t j;
  for (i = 0; i + 1u < a->argc; i += 2u) {
    key = face_norm(m, a->args[i]);
    if (key == NULL)
      return 0;
    for (j = 0; j < key->conj_count; j++)
      if (!conj_covered(m, level, face_part(m, key, j), on_conj(m, a->args[i + 1u], &key->conj[j], 0), b))
        return 0;
  }
  return 1;
}

/* 1 when OTHER agrees with each branch of the Kan cap CAP on its face.
   glue_elem_cap leaves no true key in dom, so each conjunction eliminates at
   least one interval variable on both sides. */
static int conv_glue_cap(Machine *m, uint32_t level, const Value *cap, const Value *other) {
  const Value *key;
  const Value *br;
  uint32_t i;
  uint32_t j;
  if (cap == NULL)
    return 1;
  if (!val_is(cap, OP_SYSTEM))
    return 0;
  for (i = 0; i + 1u < cap->argc; i += 2u) {
    key = face_norm(m, cap->args[i]);
    if (key == NULL)
      return 0;
    for (j = 0; j < key->conj_count; j++) {
      if (key->conj[j].count == 0u)
        return 0;
      br = on_conj(m, cap->args[i + 1u], &key->conj[j], 0);
      if (!conv_values(m, level, line_at(m, br, val_iend(m, 1)), on_conj(m, other, &key->conj[j], 0)))
        return 0;
    }
  }
  return 1;
}

/* The last argument of an operation is compared in the loop, so a long
   list does not nest. */
static int conv_loop(Machine *m, uint32_t level, const Value *a, const Value *b) {
  uint32_t i;
  while (a != NULL && b != NULL && spend(m, 1)) {
    if (a->kind == VAL_LAM || b->kind == VAL_LAM)
      return conv_fun(m, level, a, b);
    if (a->kind == VAL_PLAM || b->kind == VAL_PLAM)
      return conv_path(m, level, a, b);
    if ((val_is(a, OP_PAIR) || val_is(a, OP_PACK)) && scrut_of(b) == SCRUT_NEUTRAL)
      return conv_pair(m, level, a, b);
    if ((val_is(b, OP_PAIR) || val_is(b, OP_PACK)) && scrut_of(a) == SCRUT_NEUTRAL)
      return conv_pair(m, level, b, a);
    if (a->kind != b->kind)
      return 0;
    switch (a->kind) {
    case VAL_NAT:
    case VAL_UNIV:
    case VAL_VAR:
      return a->nat == b->nat;
    case VAL_INT:
      return bigint_eq(&a->bigint, &b->bigint);
    case VAL_TEXT:
    case VAL_BYTES:
      return a->byte_len == b->byte_len && (a->byte_len == 0u || memcmp(a->bytes, b->bytes, a->byte_len) == 0);
    case VAL_LAM:
    case VAL_PLAM:
      return 0;
    case VAL_PI:
    case VAL_SIGMA:
      return conv_binder(m, level, a, b);
    case VAL_PATHP:
      return conv_pathp(m, level, a, b);
    case VAL_IVAL:
      return ival_equal(a, b);
    case VAL_PAPP:
    case VAL_APP:
      if (!conv_values(m, level, a->dom, b->dom))
        return 0;
      a = a->arg;
      b = b->arg;
      break;
    case VAL_OP:
    case VAL_STUCK:
      if (val_is(a, OP_SYSTEM) && val_is(b, OP_SYSTEM))
        return conv_system(m, level, a, b) && conv_system(m, level, b, a);
      if (!same_head(a, b))
        return 0;
      if (a->argc == 0)
        return 1;
      if (val_is(a, OP_GLUE_ELEM) && a->dom != b->dom) {
        for (i = 0; i < a->argc; i++)
          if (!conv_values(m, level, a->args[i], b->args[i]))
            return 0;
        return conv_glue_cap(m, level, a->dom, b) && conv_glue_cap(m, level, b->dom, a);
      }
      for (i = 0; i + 1u < a->argc; i++)
        if (!conv_values(m, level, a->args[i], b->args[i]))
          return 0;
      a = a->args[a->argc - 1u];
      b = b->args[b->argc - 1u];
      break;
    }
  }
  return 0;
}

int conv_values(Machine *m, uint32_t level, const Value *a, const Value *b) {
  int same;
  if (a == NULL || b == NULL || !enter(m))
    return 0;
  same = conv_loop(m, level, a, b);
  m->depth--;
  return same;
}

static Core *new_core(Machine *m, CoreKind kind) {
  Core *c = arena_alloc(m->arena, sizeof *c);
  if (c == NULL) {
    oom(m);
    return NULL;
  }
  c->kind = kind;
  return c;
}

static const Core *core_leaf(Machine *m, CoreKind kind, uint64_t nat) {
  Core *c = new_core(m, kind);
  if (c != NULL)
    c->nat = nat;
  return c;
}

static const Core *quote_var(Machine *m, uint32_t level, const Value *v) {
  Core *c;
  if (v->nat >= level) {
    internal(m, "a variable above its level");
    return NULL;
  }
  c = new_core(m, CORE_VAR);
  if (c != NULL)
    c->index = level - 1u - (uint32_t)v->nat;
  return c;
}

static const Core *quote_app(Machine *m, uint32_t level, const Value *v) {
  const Core *fn = quote_value(m, level, v->dom);
  const Core *arg = quote_value(m, level, v->arg);
  Core *c;
  if (fn == NULL || arg == NULL)
    return NULL;
  c = new_core(m, CORE_APP);
  if (c == NULL)
    return NULL;
  c->a = fn;
  c->b = arg;
  return c;
}

static const Core *core_pair(Machine *m, CoreKind kind, const Core *a, const Core *b) {
  Core *c;
  if (a == NULL || (b == NULL && kind != CORE_INEG))
    return NULL;
  c = new_core(m, kind);
  if (c == NULL)
    return NULL;
  c->a = a;
  c->b = b;
  return c;
}

/* The two ends of a PATHP or a PAPP value. */
static const Core *const *quote_ends(Machine *m, uint32_t level, const Value *v) {
  const Core **ends = arena_alloc(m->arena, 2u * sizeof *ends);
  if (ends == NULL) {
    oom(m);
    return NULL;
  }
  if (v->argc != 2 || v->args[0] == NULL || v->args[1] == NULL) {
    internal(m, "a path with no ends");
    return NULL;
  }
  ends[0] = quote_value(m, level, v->args[0]);
  ends[1] = quote_value(m, level, v->args[1]);
  return ends[0] != NULL && ends[1] != NULL ? ends : NULL;
}

static const Core *quote_binder(Machine *m, uint32_t level, const Value *v, CoreKind kind) {
  int has_dom = kind == CORE_PI || kind == CORE_SIGMA;
  int interval = kind == CORE_PLAM || kind == CORE_PATHP;
  const Core *dom = has_dom ? quote_value(m, level, v->dom) : NULL;
  const Core *body = quote_value(m, level + 1u, closure_apply(m, v, interval ? val_ivar(m, level) : val_var(m, level)));
  const Core *const *ends = kind == CORE_PATHP ? quote_ends(m, level, v) : NULL;
  Core *c;
  if (body == NULL || (dom == NULL && has_dom) || (ends == NULL && kind == CORE_PATHP))
    return NULL;
  c = new_core(m, kind);
  if (c == NULL)
    return NULL;
  c->name = v->name;
  c->a = dom;
  c->b = body;
  c->args = ends;
  c->argc = ends != NULL ? 2u : 0u;
  return c;
}

static const Core *quote_lit(Machine *m, uint32_t level, uint32_t lit) {
  Core *c;
  if ((lit >> 1u) >= level) {
    internal(m, "an interval variable above its level");
    return NULL;
  }
  c = new_core(m, CORE_VAR);
  if (c == NULL)
    return NULL;
  c->index = level - 1u - (lit >> 1u);
  return (lit & 1u) != 0u ? core_pair(m, CORE_INEG, c, NULL) : c;
}

static const Core *quote_ival(Machine *m, uint32_t level, const Value *v) {
  const Core *out = core_leaf(m, CORE_IZERO, 0);
  const Core *t;
  const IConj *k;
  uint32_t i;
  uint32_t j;
  for (i = 0; i < v->conj_count; i++) {
    k = &v->conj[i];
    t = k->count == 0 ? core_leaf(m, CORE_IONE, 0) : quote_lit(m, level, k->lits[0]);
    for (j = 1; j < k->count; j++)
      t = core_pair(m, CORE_IMEET, t, quote_lit(m, level, k->lits[j]));
    out = i == 0 ? t : core_pair(m, CORE_IJOIN, out, t);
  }
  return out;
}

static const Core *quote_papp(Machine *m, uint32_t level, const Value *v) {
  const Core *path = quote_value(m, level, v->dom);
  const Core *r = quote_value(m, level, v->arg);
  const Core *const *ends = quote_ends(m, level, v);
  Core *c;
  if (path == NULL || r == NULL || ends == NULL)
    return NULL;
  c = new_core(m, CORE_PAPP);
  if (c == NULL)
    return NULL;
  c->a = path;
  c->b = r;
  c->args = ends;
  c->argc = 2;
  return c;
}

static const Core *quote_op(Machine *m, uint32_t level, const Value *v) {
  /* The inferred line of a PathP can contain a glue value at an open
     interval. Keep its cap among the Core arguments so a later evaluation
     at an endpoint can return the original tube (eval_op). */
  uint32_t argc = v->argc;
  const Core **args = arena_alloc(m->arena, ((size_t)argc + 1u) * sizeof *args);
  Core *c;
  uint32_t i;
  if (args == NULL) {
    oom(m);
    return NULL;
  }
  for (i = 0; i < argc; i++) {
    args[i] = quote_value(m, level, v->args[i]);
    if (args[i] == NULL)
      return NULL;
  }
  if (val_is(v, OP_GLUE_ELEM) && v->dom != NULL) {
    args[argc] = quote_value(m, level, v->dom);
    if (args[argc] == NULL)
      return NULL;
    argc++;
  }
  c = new_core(m, CORE_OP);
  if (c == NULL)
    return NULL;
  c->op = v->op;
  c->inst = v->inst;
  c->field = v->field;
  c->args = args;
  c->argc = argc;
  return c;
}

static const Core *core_int_val(Machine *m, BigInt bi) {
  Core *c = new_core(m, CORE_INT);
  if (c != NULL)
    c->bigint = bi;
  return c;
}

static const Core *core_bytes_val(Machine *m, CoreKind kind, const unsigned char *bytes, size_t len) {
  Core *c = new_core(m, kind);
  if (c != NULL) {
    c->bytes = bytes;
    c->byte_len = len;
  }
  return c;
}

static const Core *quote_inner(Machine *m, uint32_t level, const Value *v) {
  switch (v->kind) {
  case VAL_NAT:
    return core_leaf(m, CORE_NAT, v->nat);
  case VAL_INT:
    return core_int_val(m, v->bigint);
  case VAL_TEXT:
    return core_bytes_val(m, CORE_TEXT, v->bytes, v->byte_len);
  case VAL_BYTES:
    return core_bytes_val(m, CORE_BYTES, v->bytes, v->byte_len);
  case VAL_UNIV:
    return core_leaf(m, CORE_UNIV, v->nat);
  case VAL_VAR:
    return quote_var(m, level, v);
  case VAL_APP:
    return quote_app(m, level, v);
  case VAL_LAM:
    return quote_binder(m, level, v, CORE_LAM);
  case VAL_PI:
    return quote_binder(m, level, v, CORE_PI);
  case VAL_SIGMA:
    return quote_binder(m, level, v, CORE_SIGMA);
  case VAL_OP:
  case VAL_STUCK:
    return quote_op(m, level, v);
  case VAL_PLAM:
    return quote_binder(m, level, v, CORE_PLAM);
  case VAL_PATHP:
    return quote_binder(m, level, v, CORE_PATHP);
  case VAL_IVAL:
    return quote_ival(m, level, v);
  case VAL_PAPP:
    return quote_papp(m, level, v);
  }
  internal(m, "an unknown value");
  return NULL;
}

const Core *quote_value(Machine *m, uint32_t level, const Value *v) {
  const Core *c;
  if (v == NULL || !enter(m))
    return NULL;
  c = quote_inner(m, level, v);
  m->depth--;
  return c;
}

const char *op_name(const Machine *m, Op op, uint32_t inst, uint32_t field) {
  if (op == OP_FAMILY)
    return inst < m->family_count ? m->families[inst].name : "?";
  if (op == OP_CTOR)
    return inst < m->ctor_count ? m->ctors[inst].name : "?";
  if (op == OP_PROJ)
    return inst < m->ctor_count && field < m->ctors[inst].field_count ? m->ctors[inst].fields[field].name : "?";
  return (size_t)op < sizeof OP_NAMES / sizeof OP_NAMES[0] ? OP_NAMES[op] : "?";
}

/* The printer keeps len + 4 <= cap, so "..." always fits. */
typedef struct {
  Machine *m;
  char *buf;
  size_t cap;
  size_t len;
  int full;
  int unprintable;
  const char *const *names;
  uint32_t name_count;
  const char *extra[PRINT_NAMES_MAX];
  uint32_t extra_count;
  unsigned depth;
} Printer;

static void put(Printer *p, const char *s) {
  size_t n = strlen(s);
  if (p->full)
    return;
  if (p->len + n + 4u <= p->cap) {
    memcpy(p->buf + p->len, s, n + 1u);
    p->len += n;
    return;
  }
  memcpy(p->buf + p->len, "...", 4u);
  p->len += 3u;
  p->full = 1;
}

static void print_op_name(Printer *p, const Value *v) {
  const char *name = op_name(p->m, v->op, v->inst, v->field);
  /* Generated cofamily names have no spelling in the surface lexer. */
  if (strchr(name, '.') != NULL || strcmp(name, "?") == 0) {
    put(p, "?");
    p->full = 1;
    return;
  }
  put(p, name);
}

static const char *var_name(const Printer *p, uint64_t level) {
  if (level < p->name_count && p->names[level] != NULL)
    return p->names[level];
  if (level >= p->name_count && level - p->name_count < p->extra_count && level - p->name_count < PRINT_NAMES_MAX)
    return p->extra[level - p->name_count];
  return "_";
}

static void print_value(Printer *p, const Value *v, int atom);

static int is_glue(const Value *v) {
  return v != NULL && (v->kind == VAL_OP || v->kind == VAL_STUCK) && (v->op == OP_GLUE || v->op == OP_GLUE_ELEM || v->op == OP_UNGLUE);
}

static int is_chain(const Value *v) {
  return v != NULL && (v->kind == VAL_OP || v->kind == VAL_STUCK) && v->argc > 0 && v->op != OP_SYSTEM && v->op != OP_FIN_CASE && !is_glue(v);
}

static int print_name_taken(const Printer *p, const char *name) {
  if (strcmp(name, "PathP") == 0 || strcmp(name, "i0") == 0 || strcmp(name, "i1") == 0)
    return 1; /* printed path types and interval ends are outside OP_NAMES */
  for (uint32_t i = 0; i < p->name_count; i++)
    if (p->names[i] != NULL && strcmp(p->names[i], name) == 0)
      return 1;
  for (uint32_t i = 0; i < p->extra_count && i < PRINT_NAMES_MAX; i++)
    if (strcmp(p->extra[i], name) == 0)
      return 1;
  for (size_t i = 0; i < sizeof OP_NAMES / sizeof OP_NAMES[0]; i++)
    if (strcmp(OP_NAMES[i], name) == 0)
      return 1;
  for (uint32_t i = 0; i < p->m->family_count; i++)
    if (strcmp(p->m->families[i].name, name) == 0)
      return 1;
  for (uint32_t i = 0; i < p->m->ctor_count; i++) {
    const CtorInfo *ctor = &p->m->ctors[i];
    if (ctor->name != NULL && strcmp(ctor->name, name) == 0)
      return 1;
    for (uint32_t j = 0; j < ctor->field_count; j++)
      if (strcmp(ctor->fields[j].name, name) == 0)
        return 1;
  }
  return 0;
}

static void print_binder(Printer *p, const Value *v) {
  uint32_t level = p->name_count + p->extra_count;
  const char *name = v->name != NULL ? v->name : "x";
  char fresh[32];
  uint32_t suffix = 0;
  /* These generated closures can depend on hidden position types. */
  if (name[0] == '.') {
    put(p, "?");
    p->full = 1;
    return;
  }
  while (print_name_taken(p, name) || name[0] == '%') {
    snprintf(fresh, sizeof fresh, "x%u", ++suffix);
    name = fresh;
  }
  int interval = v->kind == VAL_PLAM || v->kind == VAL_PATHP;
  const Value *body = closure_apply(p->m, v, interval ? val_ivar(p->m, level) : val_var(p->m, level));
  int binder_dom = v->dom != NULL && (v->dom->kind == VAL_PI || v->dom->kind == VAL_SIGMA || v->dom->kind == VAL_LAM || v->dom->kind == VAL_UNIV);
  switch (v->kind) {
  case VAL_LAM:
  case VAL_PLAM:
    put(p, "fun ");
    put(p, name);
    put(p, " => ");
    break;
  case VAL_PATHP:
    put(p, "PathP (fun ");
    put(p, name);
    put(p, " => ");
    break;
  case VAL_PI:
    if (v->name == NULL) {
      print_value(p, v->dom, binder_dom);
      put(p, " -> ");
      break;
    }
    put(p, "(");
    put(p, name);
    put(p, " : ");
    print_value(p, v->dom, 0);
    put(p, ") -> ");
    break;
  case VAL_SIGMA:
    put(p, "Sigma (");
    put(p, name);
    put(p, " : ");
    print_value(p, v->dom, 0);
    put(p, ") ");
    break;
  case VAL_NAT:
  case VAL_INT:
  case VAL_TEXT:
  case VAL_BYTES:
  case VAL_UNIV:
  case VAL_OP:
  case VAL_VAR:
  case VAL_APP:
  case VAL_STUCK:
  case VAL_IVAL:
  case VAL_PAPP:
    break;
  }
  if (p->extra_count < PRINT_NAMES_MAX)
    p->extra[p->extra_count] = name;
  p->extra_count++;
  print_value(p, body, v->kind == VAL_SIGMA);
  p->extra_count--;
  if (v->kind == VAL_PATHP) {
    put(p, ") ");
    print_value(p, v->args[0], 1);
    put(p, " ");
    print_value(p, v->args[1], 1);
  }
}

/* A join of meets: a meet binds closer than a join, so only an atom
   position needs parentheses. */
static void print_ival(Printer *p, const Value *v, int atom) {
  int parens = atom && (v->conj_count > 1u || (v->conj_count == 1u && v->conj[0].count > 1u));
  uint32_t i;
  uint32_t j;
  uint32_t lit;
  put(p, v->conj_count == 0 ? "i0" : "");
  put(p, parens ? "(" : "");
  for (i = 0; i < v->conj_count; i++) {
    put(p, i == 0 ? "" : " \\/ ");
    put(p, v->conj[i].count == 0 ? "i1" : "");
    for (j = 0; j < v->conj[i].count; j++) {
      lit = v->conj[i].lits[j];
      put(p, j == 0 ? "" : " /\\ ");
      put(p, (lit & 1u) != 0 ? "~" : "");
      put(p, var_name(p, lit >> 1u));
    }
  }
  put(p, parens ? ")" : "");
}

/* A system prints as its tube, `fun i => [ k -> t, ... ]`: each branch is
   applied to ONE fresh interval name, so all bodies share that binder. A
   key is in the outer context. A GLUE tube prints `fun (_ : I) => [ ... ]`:
   the Glue rules refuse other binders, and a Glue branch does not use it. */
static void print_system(Printer *p, const Value *v, int atom, int glue) {
  uint32_t level = p->name_count + p->extra_count;
  const Value *first = v->argc >= 2u ? v->args[1] : NULL;
  const char *name = first != NULL && first->kind == VAL_PLAM && first->name != NULL ? first->name : "i";
  char fresh[32];
  uint32_t suffix = 0;
  uint32_t k;
  name = glue ? "_" : name;
  while (!glue && (print_name_taken(p, name) || name[0] == '%')) {
    snprintf(fresh, sizeof fresh, "_x%u", suffix++);
    name = fresh;
  }
  put(p, atom ? "(" : "");
  put(p, "fun ");
  put(p, glue ? "(_ : I)" : name);
  put(p, " => [");
  if (p->extra_count < PRINT_NAMES_MAX)
    p->extra[p->extra_count] = name;
  p->extra_count++;
  for (k = 0; k + 1u < v->argc; k += 2u) {
    put(p, k == 0 ? " " : ", ");
    print_value(p, v->args[k], 0);
    put(p, " -> ");
    print_value(p, line_at(p->m, v->args[k + 1u], val_ivar(p->m, level)), 0);
  }
  p->extra_count--;
  put(p, " ]");
  put(p, atom ? ")" : "");
}

/* Glue A phi sys, glue sys a and unglue g. glue does not print phi, and
   unglue does not print A, phi and sys: the checker reads them from the
   type. */
static void print_glue(Printer *p, const Value *v, int atom) {
  uint32_t first = v->op == OP_UNGLUE ? 3u : v->op == OP_GLUE_ELEM ? 1u : 0u;
  uint32_t i;
  /* Surface glue syntax has no Kan cap, so printing a capped element is
     diagnostic-only and cannot replay (OP_FIN_CASE in print_other). */
  if (v->op == OP_GLUE_ELEM && v->dom != NULL)
    p->unprintable = 1;
  put(p, atom ? "(" : "");
  print_op_name(p, v);
  for (i = first; i < v->argc; i++) {
    put(p, " ");
    if (val_is(v->args[i], OP_SYSTEM))
      print_system(p, v->args[i], 1, 1);
    else
      print_value(p, v->args[i], 1);
  }
  put(p, atom ? ")" : "");
}

static void print_text_lit(Printer *p, const unsigned char *bytes, size_t len) {
  size_t i = 0u;
  char esc[16];
  put(p, "\"");
  while (i < len && !p->full) {
    unsigned char b = bytes[i];
    if (b == '\\') { put(p, "\\\\"); i++; }
    else if (b == '"') { put(p, "\\\""); i++; }
    else if (b == '\n') { put(p, "\\n"); i++; }
    else if (b == '\t') { put(p, "\\t"); i++; }
    else if (b == '\r') { put(p, "\\r"); i++; }
    else if (b == '{') { put(p, "\\{"); i++; }
    else if (b < 0x20u || b == 0x7Fu) {
      snprintf(esc, sizeof esc, "\\u{%x}", (unsigned)b);
      put(p, esc);
      i++;
    } else if (b < 0x80u) {
      char ch[2];
      ch[0] = (char)b;
      ch[1] = '\0';
      put(p, ch);
      i++;
    } else {
      size_t w = utf8_step(bytes, len, i, NULL);
      char utf[5];
      if (w == 0u || w > 4u) {
        snprintf(esc, sizeof esc, "\\u{%x}", (unsigned)b);
        put(p, esc);
        i++;
      } else {
        memcpy(utf, bytes + i, w);
        utf[w] = '\0';
        put(p, utf);
        i += w;
      }
    }
  }
  put(p, "\"");
}

static void print_bytes_lit(Printer *p, const unsigned char *bytes, size_t len) {
  size_t i;
  char esc[8];
  put(p, "b\"");
  for (i = 0u; i < len && !p->full; i++) {
    unsigned char b = bytes[i];
    if (b == '\\') put(p, "\\\\");
    else if (b == '"') put(p, "\\\"");
    else if (b == '\n') put(p, "\\n");
    else if (b == '\t') put(p, "\\t");
    else if (b == '\r') put(p, "\\r");
    else if (b >= 0x20u && b < 0x7Fu) {
      char ch[2];
      ch[0] = (char)b;
      ch[1] = '\0';
      put(p, ch);
    } else {
      snprintf(esc, sizeof esc, "\\x%02x", (unsigned)b);
      put(p, esc);
    }
  }
  put(p, "\"");
}

static void print_int_lit(Printer *p, const BigInt *bi) {
  char *dec = NULL;
  if (!bigint_to_dec(p->m->arena, bi, &dec, NULL)) {
    p->full = 1;
    return;
  }
  put(p, dec);
}

static void print_other(Printer *p, const Value *v, int atom) {
  char num[96];
  if (v == NULL) {
    put(p, "?");
    return;
  }
  /* Internal finite cases have no surface form. Do not report printable
     source syntax when replay would resolve an unknown or unrelated name. */
  if ((v->kind == VAL_OP || v->kind == VAL_STUCK) && v->op == OP_FIN_CASE) {
    put(p, "?");
    p->full = 1;
    return;
  }
  if (v->kind == VAL_OP && v->op == OP_SYSTEM) {
    print_system(p, v, atom, 0);
    return;
  }
  if (is_glue(v)) {
    print_glue(p, v, atom);
    return;
  }
  switch (v->kind) {
  case VAL_NAT:
    snprintf(num, sizeof num, "%llu", (unsigned long long)v->nat);
    put(p, num);
    return;
  case VAL_INT:
    print_int_lit(p, &v->bigint);
    return;
  case VAL_TEXT:
    print_text_lit(p, v->bytes, v->byte_len);
    return;
  case VAL_BYTES:
    print_bytes_lit(p, v->bytes, v->byte_len);
    return;
  case VAL_VAR:
    put(p, var_name(p, v->nat));
    return;
  case VAL_OP:
  case VAL_STUCK:
    print_op_name(p, v);
    return;
  case VAL_IVAL:
    print_ival(p, v, atom);
    return;
  case VAL_UNIV:
  case VAL_APP:
  case VAL_LAM:
  case VAL_PI:
  case VAL_SIGMA:
  case VAL_PLAM:
  case VAL_PATHP:
  case VAL_PAPP:
    break;
  }
  if (atom)
    put(p, "(");
  switch (v->kind) {
  case VAL_UNIV:
    snprintf(num, sizeof num, "Type %llu", (unsigned long long)v->nat);
    put(p, num);
    break;
  case VAL_APP:
    print_value(p, v->dom, v->dom->kind != VAL_APP && v->dom->kind != VAL_VAR);
    put(p, " ");
    print_value(p, v->arg, 1);
    break;
  case VAL_LAM:
  case VAL_PI:
  case VAL_SIGMA:
  case VAL_PLAM:
  case VAL_PATHP:
    print_binder(p, v);
    break;
  case VAL_PAPP:
    print_value(p, v->dom, v->dom->kind != VAL_PAPP && v->dom->kind != VAL_APP && v->dom->kind != VAL_VAR);
    put(p, " @ ");
    print_value(p, v->arg, 1);
    break;
  case VAL_NAT:
  case VAL_INT:
  case VAL_TEXT:
  case VAL_BYTES:
  case VAL_VAR:
  case VAL_OP:
  case VAL_STUCK:
  case VAL_IVAL:
    break;
  }
  if (atom)
    put(p, ")");
}

/* A map prints as mapOf [(K, V), (K, V)] (slice K4a0). */
static void print_kmap(Printer *p, const Value *v, int atom) {
  uint32_t i;
  if (atom)
    put(p, "(");
  put(p, "mapOf [");
  for (i = 0; i + 1u < v->argc && !p->full; i += 2u) {
    put(p, i == 0u ? "(" : ", (");
    print_value(p, v->args[i], 0);
    put(p, ", ");
    print_value(p, v->args[i + 1u], 0);
    put(p, ")");
  }
  put(p, "]");
  if (atom)
    put(p, ")");
}

/* An operation prints as its name and its arguments. The last argument is
   printed in the loop, so a long list does not nest. */
static void print_value(Printer *p, const Value *v, int atom) {
  uint32_t open = 0;
  uint32_t i;
  if (p->depth >= PRINT_DEPTH_MAX) {
    put(p, "...");
    p->full = 1;
    return;
  }
  p->depth++;
  while (is_chain(v) && !val_is(v, OP_KMAP_OF) && !val_is(v, OP_GMAP_OF) && !p->full) {
    uint32_t count = v->argc - 1u;
    if (atom) {
      put(p, "(");
      open++;
    }
    print_op_name(p, v);
    /* A family fold omits RES. A block fold prints its targets first. */
    if (v->op == OP_FOLD_FAMILY) {
      const FamilyInfo *f = &p->m->families[v->inst];
      count--;
      if (f->block_count > 1u) {
        count -= f->block_count;
        for (i = 0; i < f->block_count; i++) {
          put(p, " ");
          print_value(p, v->args[count + i], 1);
        }
      }
    }
    /* The value type of mapGet and mapSet is inferred by the surface form. */
    for (i = v->op == OP_KMAP_GET || v->op == OP_KMAP_SET ? 1u : 0u; i < count; i++) {
      put(p, " ");
      print_value(p, v->args[i], 1);
    }
    put(p, " ");
    v = v->args[v->argc - 1u];
    atom = 1;
  }
  if (val_is(v, OP_KMAP_OF) || val_is(v, OP_GMAP_OF))
    print_kmap(p, v, atom);
  else
    print_other(p, v, atom);
  for (i = 0; i < open; i++)
    put(p, ")");
  p->depth--;
}

int value_print(Machine *m, const char *const *names, uint32_t name_count, const Value *v, char *buf, size_t cap) {
  Printer p;
  if (cap == 0)
    return 0;
  buf[0] = '\0';
  if (cap < 4u)
    return 0;
  memset(&p, 0, sizeof p);
  p.m = m;
  p.buf = buf;
  p.cap = cap;
  p.names = names;
  p.name_count = name_count;
  print_value(&p, v, 0);
  return !p.full && !p.unprintable && !m->diag->set;
}

/* Private helper exports for front/ops.c (front/eval_int.h, S6 U4). */
const Value *ev_oom(Machine *m) { return oom(m); }
const Value *ev_internal(Machine *m, const char *what) { return internal(m, what); }
int ev_spend(Machine *m, uint64_t steps) { return spend(m, steps); }
int ev_spend_bytes(Machine *m, uint64_t len) { return spend_bytes(m, len); }
int ev_spend_square(Machine *m, uint64_t len) { return spend_square(m, len); }
int ev_enter(Machine *m) { return enter(m); }
Value *ev_new_value(Machine *m, ValKind kind) { return new_value(m, kind); }
const Value *ev_make(Machine *m, ValKind kind, Op op, uint32_t inst, uint32_t argc, const Value *a, const Value *b, const Value *c) {
  return make(m, kind, op, inst, argc, a, b, c);
}
const Value *ev_constant(Machine *m, Op op) { return constant(m, op); }
const Value *ev_flag(Machine *m, int yes) { return flag(m, yes); }
const Value *ev_bool_val(Machine *m, int yes) { return bool_val(m, yes); }
const Value *ev_some_val(Machine *m, const Value *x) { return some_val(m, x); }
int ev_blocked(Machine *m, const Value *s, Op op, uint32_t inst, uint32_t field, const Value *const *a, uint32_t n, const Value **out) {
  return blocked(m, s, op, inst, field, a, n, out);
}
int ev_text_blocked(Machine *m, Op op, const Value *const *a, uint32_t n, const Value **out) {
  return text_blocked(m, op, a, n, out);
}
void ev_buf_init(EvValBuf *buf) { buf_init(buf); }
int ev_buf_push(Machine *m, EvValBuf *buf, const Value *v) { return buf_push(m, buf, v); }
int ev_spine_of(Machine *m, const Value *xs, EvSpine *out) { return spine_of(m, xs, out); }
const Value *ev_build_list(Machine *m, const Value *const *items, uint32_t count, const Value *tail) {
  return build_list(m, items, count, tail);
}
int ev_list_closed(Machine *m, Op op, const Value *xs, const Value *const *a, uint32_t n, EvSpine *s, const Value **out) {
  return list_closed(m, op, xs, a, n, s, out);
}
unsigned char *ev_text_buf(Machine *m, size_t len) { return text_buf(m, len); }
void ev_bytes_copy(unsigned char *dst, const unsigned char *src, size_t len) { bytes_copy(dst, src, len); }
const unsigned char *ev_bytes_at(const Value *v, size_t pos) { return bytes_at(v, pos); }

void ev_fold_begin(Machine *m, FoldGc *g) {
  if (m != NULL && m->fold_gc != NULL && m->arena != NULL && m->arena->reserve != NULL) {
    g->mark = arena_mark(m->arena);
    g->limit = FOLD_GC_MIN;
  } else {
    memset(g, 0, sizeof *g);
  }
}

const Value *ev_fold_step(Machine *m, FoldGc *g, const Value *acc) {
  if (acc == NULL || g == NULL || g->limit == 0u || m == NULL || m->fold_gc == NULL)
    return acc;
  if (m->arena->used_bytes <= g->mark.used_bytes ||
      m->arena->used_bytes - g->mark.used_bytes < g->limit)
    return acc;
  return m->fold_gc(m, g, acc);
}

// What AgentHub hides: one list for the viewer (desktop/secrets.cpp) and the watcher (hide-secrets.ps1).
// Each rule is a pattern and what is shown instead, used in this order. Letter case is ignored.
// Keep one rule a line, in syntax that .NET and ICU share, and let no character match in two ways inside a repeat: that can take minutes. tests/secret-cases.json checks both programs.

// A quick look first: text with none of these words is left alone, so a new rule needs its word here.
{uR"re(sk-|gh[oprsu]_|github_pat_|a[ks]ia|aiza|xox|bearer|private key|passw(?:or)?d(?!s)|pwd|api[\x20_-]?key|secret(?!s)|token(?!s))re", u""},
// Private key blocks, up to the end of the text if the block is cut off.
{uR"re(-----BEGIN [A-Z0-9 ]{0,40}PRIVATE KEY(?: BLOCK)?-----[\s\S]*?(?:-----END [A-Z0-9 ]{0,40}PRIVATE KEY(?: BLOCK)?-----|\z))re", u"[hidden key]"},
// Keys with a known beginning, also when cut off. An escape or a color code can touch the key. sk- needs a part that looks random: sk-12 is a task.
{uR"re((?:(?<![A-Za-z0-9])|(?<=\\[abfnrtv])|(?<=\\u[0-9a-f]{4})|(?<=%[0-9a-f]{2})|(?<=\x1b\[[0-9;]{0,12}m))(?:sk-(?:ant|proj)-[A-Za-z0-9_-]{4,}|sk-(?=(?:[A-Za-z0-9_-]{0,200}-)?(?:[A-Za-z0-9_]{16,}|(?=[a-z_]*[0-9])(?=[0-9_]*[a-z])[a-z0-9_]{8,}))[A-Za-z0-9_-]+|gh[oprsu]_[A-Za-z0-9_]{4,}|github_pat_[A-Za-z0-9_]{4,}|AKIA[A-Z0-9]{4,}|ASIA(?=[A-Z]*[0-9])[A-Z0-9]{8,}|AIza(?:Sy[A-Za-z0-9_-]{2,}|[A-Za-z0-9_-]{16,})|xox[a-z]-[A-Za-z0-9_-]{4,}))re", u"[hidden key]"},
// Bearer tokens. A short one needs a digit: "the bearer token" is ordinary text.
{uR"re((bearer[\s:="']{1,5})(?:(?=[A-Za-z._~+/=-]{0,200}[0-9])[A-Za-z0-9._~+/=-]{8,}|[A-Za-z0-9_]{20,}))re", u"$1[hidden key]"},
// A value after a name and : or =, quoted or not, on the same line or alone on the next one.
{uR"re(((?:password|passwd|pwd)[\\"'`*_\])]{0,6}[^\S\r\n]{0,9}(?>:(?!:)=?|=+>?)(?:[*_]{1,3}(?=\s))?(?:[^\S\r\n]*|(?>(?:[^\S\r\n]{0,99}(?:`{3}[a-z]{0,9})?[^\S\r\n]{0,99}\r?\n){1,3})[^\S\r\n]*(?=\S*[^\s:][^\S\r\n]*(?:[\r\n]|\z)))(?!\\*["'`]?\[hidden (?:key|password)\](?![^\s"'`.,;:)\]\}\\]))(?!(?:\\*"){2}(?![A-Za-z0-9])|''(?![A-Za-z0-9]))(?=[\s"'\\`]{0,3}\S*[^\s!-/:-@\[-`\{-~])(?:(\\*["'`])(?=(?:(?!\2)(?>\\\\\\.|\\.|[^\\\r\n])){1,500}\2))?)(?:(?:(?!\2)(?>\\\\\\.|\\.|[^\\\r\n])){1,500}(?=\2)|(?:(?:bearer|basic)[^\S\r\n]+)?\S+(?:(?<=\[hidden) (?:key|password)\]\S*)*))re", u"$1[hidden password]"},
// The same after these names, but "token: 148" is a count.
{uR"re(((?:api[\x20_-]?key|secret(?:[\x20_-]?(?:access[\x20_-]?)?key)?|token(?![\\"'`*_\])]{0,6}[^\S\r\n]{0,9}[:=]+[\s"'`*\\]{0,9}\$?[0-9][0-9.,]{0,15}[km%]?(?![^\s"'`.,;:)\]\}\\])))[\\"'`*_\])]{0,6}[^\S\r\n]{0,9}(?>:(?!:)=?|=+>?)(?:[*_]{1,3}(?=\s))?(?:[^\S\r\n]*|(?>(?:[^\S\r\n]{0,99}(?:`{3}[a-z]{0,9})?[^\S\r\n]{0,99}\r?\n){1,3})[^\S\r\n]*(?=\S*[^\s:][^\S\r\n]*(?:[\r\n]|\z)))(?!\\*["'`]?\[hidden (?:key|password)\](?![^\s"'`.,;:)\]\}\\]))(?!(?:\\*"){2}(?![A-Za-z0-9])|''(?![A-Za-z0-9]))(?=[\s"'\\`]{0,3}\S*[^\s!-/:-@\[-`\{-~])(?:(\\*["'`])(?=(?:(?!\2)(?>\\\\\\.|\\.|[^\\\r\n])){1,500}\2))?)(?:(?:(?!\2)(?>\\\\\\.|\\.|[^\\\r\n])){1,500}(?=\2)|(?:(?:bearer|basic)[^\S\r\n]+)?\S+(?:(?<=\[hidden) (?:key|password)\]\S*)*))re", u"$1[hidden key]"},

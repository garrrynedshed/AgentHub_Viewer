# Hides API keys and passwords in everything the watcher and the Claude export write. The list is secret-rules.inc.
# If a text can't be checked, it is replaced. It is never passed on as it was.
$secretRuleFile=Join-Path $PSScriptRoot 'secret-rules.inc'
$secretRules=@()
$notChecked='[hidden: AgentHub could not check this text for keys]'
# Where a JSON string starts and ends, and what follows a name.
$stringStart=[regex]::new('(?<=(?:^|[^\\])(?:\\\\)*)"','RightToLeft')
$stringWhole=[regex]'\G"(?>(?:[^"\\]+|\\.)*)"'
$valueAfter=[regex]'\G(\s*:\s*)(?:("(?>(?:[^"\\]+|\\.)+)")|(-?[0-9][0-9.eE+-]*))'
function Read-SecretRules {
  $lines=@([IO.File]::ReadAllLines($secretRuleFile) | Where-Object { $_ -and !$_.StartsWith('//') })
  $rules=@(foreach ($line in $lines) {
    if ($line -notmatch '^\{uR"re\((.+)\)re", u"(.*)"\},$') { throw 'A rule in secret-rules.inc could not be read.' }
    # A rule that takes too long stops with an error, so the text is not shown.
    @{find=[regex]::new($Matches[1],'IgnoreCase,CultureInvariant,Compiled',[TimeSpan]::FromSeconds(2));show=$Matches[2]}
  })
  if ($rules.Count -lt 2) { throw 'secret-rules.inc has no rules.' }
  $rules
}
function Protect-Text([string]$text) {
  if (!$script:secretRules.Count) { $script:secretRules=@(Read-SecretRules) }
  if (!$script:secretRules[0].find.IsMatch($text)) { return $text }
  for ($i=1; $i -lt $script:secretRules.Count; $i++) { $text=$script:secretRules[$i].find.Replace($text,$script:secretRules[$i].show) }
  $text
}
# One string from a JSON text, quotes included. A string can itself hold a JSON file: an idea, or the manager's record.
function Protect-Literal([string]$literal) {
  $text=$literal | ConvertFrom-Json
  $isJson=$false
  if ($text -match '^\s*[\[{]') { try { $null=$text | ConvertFrom-Json; $isJson=$true } catch {} }
  $shown=if ($isJson) { Protect-Json $text } else { Protect-Text $text }
  if ($shown -ceq $text) { $literal } else { ConvertTo-Json -Compress $shown }
}
# Hides in valid JSON and keeps it valid. Throws if it can't.
function Protect-Json([string]$json) {
  if (!$script:secretRules.Count) { $script:secretRules=@(Read-SecretRules) }
  $out=[Text.StringBuilder]::new(); $at=0
  for ($word=$script:secretRules[0].find.Match($json); $word.Success; $word=$script:secretRules[0].find.Match($json,$at)) {
    $string=$stringWhole.Match($json,$stringStart.Match($json,$word.Index).Index)
    if (!$string.Success) { throw 'This is not valid JSON.' }
    [void]$out.Append($json,$at,$string.Index-$at)
    $shown=Protect-Literal $string.Value
    $at=$string.Index+$string.Length
    [void]$out.Append($shown)
    $value=$valueAfter.Match($json,$at)
    if ($value.Success) {
      # "password": "x" in two strings. The same rule decides, so ask it about password=x.
      $probe=($string.Value | ConvertFrom-Json)+'='+$(if ($value.Groups[3].Success) {$value.Groups[3].Value} else {'x'})
      $shown=Protect-Text $probe
      if ($shown -cne $probe) {
        $shown=if ($shown -like '*password]') {'"[hidden password]"'} else {'"[hidden key]"'}
        [void]$out.Append($value.Groups[1].Value).Append($shown)
        $at=$value.Index+$value.Length
      }
    }
  }
  [void]$out.Append($json,$at,$json.Length-$at)
  $out.ToString()
}
function Hide-Text([string]$text) { try { Protect-Text $text } catch { $notChecked } }
function Hide-Json([string]$json) { try { Protect-Json $json } catch { ConvertTo-Json -Compress $notChecked } }

# R43: lists private details in a prepared upload, for the customer to answer one by one. It never prints the private text itself.
# powershell -NoProfile -ExecutionPolicy Bypass -File privacy-check.ps1 -Folder <clone with the prepared commit>
# Ends with 0: nothing to answer, 1: something to answer, 2: the check could not be done. No ending means that an upload is safe.
# Rule: a file whose format or coding is uncertain is listed as not checked. It is never passed over.
param([string]$Folder, [string]$Names = "$env:USERPROFILE\.agenthub\private-names.txt", [string]$Snapshot = (Join-Path $PSScriptRoot 'office-state.js'))
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'hide-secrets.ps1')   # Read-SecretRules: the viewer's own key and password rules.
. (Join-Path $PSScriptRoot 'read-picture.ps1')
Add-Type -AssemblyName System.IO.Compression
$latin=[Text.Encoding]::GetEncoding(28591); $win=[Text.Encoding]::GetEncoding(1252); $dos=[Text.Encoding]::GetEncoding(437); $utf8=[Text.UTF8Encoding]::new($false,$true)
$maxBytes=64MB   # shortcut: bigger files are reported as not checked, raise it if an upload ever needs one
$about='(commit author and message)'; $unlike='this folder does not match its commit. Prepare the upload again'
$answerLimit=60000; $gitLimit=600000   # Milliseconds. For one answer from GitHub or from git cat-file, and for any other git call.
$dataFiles='\.(csv|tsv|xlsx?|xlsm|xlsb|ods|db|sqlite3?|mdb|accdb|parquet|feather|pkl|jsonl|ndjson|log|sav|dta|dat)$|\.local\.[a-z]+$|(^|[/!])(office-state\.js|\.env(\.\w+)?)$'
$keyFiles='\.(pem|pfx|p12|key|keystore|jks|ppk|kdbx)$|(^|[/!])id_(rsa|ed25519|ecdsa)$'
$sqlRows='(?i)\binsert\s+into\b|\bcopy\s+\S+[^;]*\bfrom\s+stdin\b'
# A picture kept as code in a text file: a data address (also cut over lines or with \/), a notebook output, or the start of a coded PNG, GIF or JPEG.
$pictureCode='data:[^,"''\s]{0,99};base64,(?:\s|\\[rn])*(?:[A-Za-z0-9+]|\\?/){40}|"image/[\w.+-]+"\s*:\s*\[?\s*"|'+'iVBORw0KG'+'go|R0lGOD[lj]h|(?<![A-Za-z0-9+/\\])\\?/9j\\?/4'

# ---------- What to look for ----------
function New-Rule([string]$kind,[string]$pattern,[string]$ordinary='(?!)') {
  # A search that takes too long stops with an error, and the file is reported as not checked.
  # The task ID rule is not compiled: with 1,800 IDs, compiling it on first use took longer than the time limit.
  @{kind=$kind;find=[regex]::new($pattern,$(if ($kind -eq 'task ID') {'CultureInvariant'} else {'CultureInvariant,Compiled'}),[TimeSpan]::FromSeconds(5));ordinary=[regex]::new($ordinary,'IgnoreCase,CultureInvariant')}
}
function Remove-Accents([string]$text) {
  if ($text -notmatch '[^\x00-\x7f]') { return $text }
  # Windows refuses to do it for a lone half of a letter pair or a letter it does not know. Then only Latin letters are kept.
  # FormKD also makes fullwidth letters plain: a fullwidth A becomes A.
  try { $text.Normalize('FormKD') -replace '\p{Mn}','' } catch { ($text -replace '[^\x00-\u024f\u1e00-\u1eff\uff00-\uffef]',' ').Normalize('FormKD') -replace '\p{Mn}','' }
}
function Measure-Letters([string]$text) { ($text -replace '\P{L}','').Length }
# Names on the list that are looked for only in part, as items to answer.
function Get-NameNotes([string[]]$people) {
  $alone=@($people | Where-Object { $_ -notmatch '\s' -and (Measure-Letters $_) -lt 3 }).Count
  $short=@($people | Where-Object { $_ -match '\S\s+\S' -and !@((Remove-Accents $_) -split '[\s"''()\[\]{}\u201c\u201d-]+' | Where-Object { (Measure-Letters $_) -ge 3 }).Count }).Count
  if ($alone) { "Names on the private list that are too short to look for: $alone. Add the family name on the same line" }
  if ($short) { "Names on the private list whose parts all have fewer than 3 letters: $short. They are found only when written in full, in the order on the list" }
}
# The IDs that are looked for. Shorter ones, and plain words, would be found in ordinary text everywhere.
function Test-Sought([string]$id) { ($id.Length -ge 5 -and $id.Contains('-')) -or ($id.Length -ge 8 -and $id -match '[0-9]' -and $id -match '[A-Za-z]') }

# Each name on the list, each part of it with 3 letters or more, a nickname in quotes or brackets, and the whole name.
function Get-NameWords([string]$name) {
  $name=Remove-Accents $name
  $quoted='["\u201c\u201d(\[{]([^"\u201c\u201d()\[\]{}]+)["\u201c\u201d)\]}]'
  $nicks=@([regex]::Matches($name,$quoted) | ForEach-Object { $_.Groups[1].Value.Trim() }); $tokens=@()
  foreach ($token in ([regex]::Replace($name,$quoted,' ') -split '\s+' | Where-Object { $_ })) { if ($token -match "^'(.+)'$") { $nicks+=$Matches[1] } else { $tokens+=$token } }
  $words=@($nicks)+@($tokens)+@($tokens | ForEach-Object { $_ -split "[-\u2010_'\u2019]" })
  $finds=@($tokens | ForEach-Object { [regex]::Escape($_) -replace '-','[-_ ]?' -replace "['\u2019]","['$([char]0x2019)]?" })
  foreach ($word in $words) { if ((Measure-Letters $word) -ge 3) { [regex]::Escape($word) -replace '-','[-_ ]?' -replace "['\u2019]","['$([char]0x2019)]?" } }
  if ($tokens.Count -gt 1) { $finds -join '[\s._,-]{0,3}'; [regex]::Escape($tokens[0].Substring(0,1))+'[._-]?'+$finds[-1] }
}

# One pattern for many words in order, built as a tree, so each place in a text is tried once for each letter and not once for each word.
function Get-Trie([string[]]$words,[string]$dash) {   # $dash is the pattern written for each hyphen.
  $alts=[Collections.Generic.List[string]]::new(); $ends=$false; $i=0
  while ($i -lt $words.Count) {
    if (!$words[$i]) { $ends=$true; $i++; continue }
    $c=$words[$i][0]; $j=$i+1
    while ($j -lt $words.Count -and $words[$j] -and $words[$j][0] -ceq $c) { $j++ }
    $alts.Add(([regex]::Escape([string]$c) -replace '-',$dash)+$(if ($j-$i -eq 1) { [regex]::Escape($words[$i].Substring(1)) -replace '-',$dash } else { Get-Trie ([string[]]@($words[$i..($j-1)] | ForEach-Object { $_.Substring(1) })) $dash }))
    $i=$j
  }
  if ($ends) { $alts.Add('') }
  if ($alts.Count -eq 1) { $alts[0] } else { "(?:$($alts -join '|'))" }
}
# $people, $networks and $folders are exact words from this PC and from the private list. $ids are the real task, idea and session IDs.
function New-PrivateRules([string[]]$people,[string[]]$computers,[string[]]$networks,[string[]]$ids,[string[]]$folders) {
  $escaped='(?<=\\[nrt])'   # In JSON and code, \n can touch the next word: "\nC:\\Users".
  # A name starts and ends at a non-letter or where the capitals change: AnnShots, ANNScore. ANNUAL is not a hit for Ann.
  $camel='(?<=\p{Ll})(?=\p{Lu})|(?<=\p{Lu})(?=\p{Lu}\p{Ll})'
  $start="(?:(?<!\p{L})|$camel|$escaped)"; $end="(?:(?!\p{L})|$camel)"
  $words=@(foreach ($name in $people) { Get-NameWords $name }) | Where-Object { $_ } | Sort-Object -Unique | Sort-Object Length -Descending
  if ($words) { New-Rule 'person name' "$start(?i:$($words -join '|'))$end" }
  New-Rule 'email address' '(?<![\w.+-])[\w.+-]+@(?:[A-Za-z0-9-]+\.)+[A-Za-z]{2,}(?!\w)' '@(.+\.)?example\.\w+$|\.(example|invalid|test|png|jpe?g|gif|svg|webp|ico|js|css|json|html)$|@users\.noreply\.github\.com$|^noreply@|^git@'
  # The account is the whole folder name after Users: kim-user is an account, user alone is not.
  $account="[^\\/\s`"'``<>|:*?,;)]+"; $ordinary='(Public|Default|All|you|your-?name|user|username|name|me|someone|example|%\w+%?|\$.*|\{.*|\.+)'
  New-Rule 'user folder' "(?i:(?:(?<![a-z])|$escaped)[a-z]:[\\/]+Users[\\/]+|/(?:mnt/)?[a-z]/Users/|(?:\\\\|//)[\w.$-]+[\\/]+(?:[a-z]\$[\\/]+)?Users[\\/]+|(?:\\\\|//)wsl(?:\$|\.localhost)[\\/]+[^\\/\s]+[\\/]+home[\\/]+|(?:(?<![a-z])|$escaped)[a-z]:[\\/]+Documents and Settings[\\/]+)$account|(?:(?<![\w.])|$escaped)/(?:Users|home)/[A-Za-z][\w.-]+|S-1-5-21-\d+" "[\\/]$ordinary$"
  New-Rule 'user folder' "(?i:(?:(?<![a-z0-9])|$escaped)[a-z]--Users-)$account" "--Users-$ordinary(?:-|$)"   # A Claude project folder, such as C--Users-you-code.
  if ($folders) {
    $plain=@($folders | ForEach-Object { [regex]::Escape((Remove-Accents $_)) }) -join '|'
    $claude=@($folders | ForEach-Object { ((Remove-Accents $_).ToCharArray() | ForEach-Object { if ("$_" -match '[A-Za-z0-9]') {"$_"} else {'[^A-Za-z0-9]'} }) -join '' }) -join '|'
    New-Rule 'private folder' "(?i:(?:(?<![A-Za-z])|$escaped)[a-z]:[\\/]+(?:$plain)(?![\p{L}0-9_-])|(?:(?<![\w.])|$escaped)/(?:mnt/)?[a-z]/(?:$plain)(?![\p{L}0-9_-])|(?:(?<![A-Za-z0-9])|$escaped)[a-z]--(?:$claude)(?![\p{L}0-9_]))"
  }
  $computer=@($computers | Where-Object { $_ } | ForEach-Object { [regex]::Escape($_) })+'(?:DESKTOP|LAPTOP)-(?=[A-Z0-9]*[0-9])[A-Z0-9]{7,8}'
  New-Rule 'computer name' "(?:(?<![A-Za-z0-9])|$escaped)(?i:$($computer -join '|'))(?![A-Za-z0-9])"
  if ($networks) { New-Rule 'network name' "(?:(?<![A-Za-z0-9])|$escaped)(?i:$(@($networks | ForEach-Object { [regex]::Escape((Remove-Accents $_)) }) -join '|'))(?![A-Za-z0-9])" }
  New-Rule 'network address' '(?<![\d.])(?:192\.168|10\.\d{1,3}|172\.(?:1[6-9]|2\d|3[01]))\.\d{1,3}\.\d{1,3}(?![\d.]*\d)|(?<![0-9A-Fa-f:-])[0-9A-Fa-f]{2}([:-])[0-9A-Fa-f]{2}(?:\1[0-9A-Fa-f]{2}){4}(?![0-9A-Fa-f:-])' '^(00[:-]){5}00$'
  # A long ID is found inside longer words too, in any letter case. A short one only as a word of its own. Then the shapes of an idea file and an agent session.
  # Each hyphen may also be written _. If the ID has a digit, also as spaces or tabs, or one line break: r99 fake widget is an ID,
  # design review is ordinary text (Project Manager decision, 2026-12-15).
  $dash={ param($id) if ($id -match '[0-9]') {'(?:[-_]|[ \t]+|[ \t]*\r?\n[ \t]*)'} else {'[-_]'} }
  $sought=@($ids | Where-Object { Test-Sought $_ } | Sort-Object -Unique | Sort-Object Length -Descending)
  $short=@($sought | Where-Object { $_.Length -lt 8 } | ForEach-Object { [regex]::Escape($_) -replace '-',(& $dash $_) })
  $known=@("(?:(?<![A-Za-z0-9-])|$escaped)20\d{6}-[a-z0-9]+(?:-[a-z0-9]+)+",'agent-a[0-9a-f]{16}')
  foreach ($digit in $true,$false) {
    $long=[string[]]@($sought | Where-Object { $_.Length -ge 8 -and ($_ -match '[0-9]') -eq $digit } | ForEach-Object { $_.ToLowerInvariant() } | Sort-Object -Unique)
    if ($long) { [Array]::Sort($long,[StringComparer]::Ordinal); $known+=Get-Trie $long (& $dash $(if ($digit) {'1'} else {''})) }
  }
  if ($short) { $known+="(?:(?<![A-Za-z0-9])|$escaped)(?:$($short -join '|'))(?![A-Za-z0-9])" }
  New-Rule 'task ID' "(?i:$($known -join '|'))"
  foreach ($rule in (Read-SecretRules | Select-Object -Skip 1)) { @{kind='key or password';find=$rule.find;ordinary=[regex]'(?!)'} }
}

# The id of each task in the viewer's snapshot: objects in a list called tasks.
function Get-TaskIds($node,[bool]$inTasks) {
  if ($node -is [Array]) { foreach ($x in $node) { Get-TaskIds $x $inTasks } }
  elseif ($node -is [Management.Automation.PSCustomObject]) {
    foreach ($p in $node.PSObject.Properties) {
      if ($inTasks -and $p.Name -eq 'id' -and $p.Value -is [string]) { $p.Value }
      elseif ($p.Value -is [Array] -or $p.Value -is [Management.Automation.PSCustomObject]) { Get-TaskIds $p.Value ($p.Name -eq 'tasks') }
    }
  }
}
# What this PC knows about itself. Parts it could not read are listed as missing, not passed over.
function Read-ThisPC([string]$names,[string]$snapshot) {
  $pc=@{people=@();computers=@($env:COMPUTERNAME);networks=@();ids=@();folders=@();missing=@()}
  if (Test-Path -LiteralPath $names) { $read=Read-TextFile ([IO.File]::ReadAllBytes($names)); if ($read) { $pc.people=@($read.text -split '[\r\n,;]+' | ForEach-Object { $_.Trim([char]0xfeff,[char]' ',[char]9) } | Where-Object { $_ -and !$_.StartsWith('#') }) } }
  if (!$pc.people) { $pc.missing+="Other people's names: the private name list is missing or empty" }
  $pc.people+=$env:USERNAME
  $account=try { Get-CimInstance Win32_UserAccount -Filter "LocalAccount=TRUE AND Name='$($env:USERNAME -replace "'","''")'" } catch {}
  if ($account) { $pc.people+=$account.FullName } else { $pc.missing+='The full name on this Windows account' }
  $pc.people=@($pc.people | Where-Object { $_ -and $_ -notin 'user','admin','administrator','owner' })
  # Any indented "label : value" line, because the labels follow the Windows language.
  $pc.networks=@(netsh wlan show profiles | ForEach-Object { if ($_ -match '^\s+.+?:\s*(\S.{2,})$') { $Matches[1].Trim() } })
  if (!$pc.networks) { $pc.missing+='Wi-Fi names: Windows listed none' }
  # Folders beside the apps, on drives other than the Windows one. The app folders are public already.
  $pc.folders=@([IO.DriveInfo]::GetDrives() | Where-Object { $_.DriveType -eq 'Fixed' -and $_.IsReady -and $_.Name.Substring(0,2) -ne $env:SystemDrive } | ForEach-Object { Get-ChildItem -LiteralPath $_.Name -Directory -ErrorAction SilentlyContinue } |
    Where-Object { !(Test-Path -LiteralPath (Join-Path $_.FullName 'dashboard\tasks.json')) } | ForEach-Object Name)
  $text=$null
  for ($try=0; $try -lt 5 -and $null -eq $text; $try++) {   # The watcher replaces this file every two seconds.
    try {
      $reader=[IO.StreamReader]::new([IO.File]::Open($snapshot,'Open','Read','ReadWrite,Delete'))
      try { $text=$reader.ReadToEnd() } finally { $reader.Dispose() }
    } catch [IO.FileNotFoundException],[IO.DirectoryNotFoundException] { break } catch { Start-Sleep -Milliseconds 500 }
  }
  if ($null -eq $text) { $pc.missing+='Real task IDs: the snapshot of the viewer could not be read'; return $pc }
  $pc.ids=@([regex]::Matches($text,'"id":\s*"([^"\\]+)"') | ForEach-Object { $_.Groups[1].Value })
  try { $tasks=@(Get-TaskIds ($text.Substring($text.IndexOf('{')).Trim().TrimEnd(';') | ConvertFrom-Json) $false | Sort-Object -Unique) }
  catch { $tasks=$null; $pc.missing+='Real task IDs: the snapshot of the viewer could not be read as data' }
  if ($null -ne $tasks) {
    if (!$tasks.Count) { $pc.missing+='Real task IDs: the snapshot of the viewer holds none' }
    $never=@($tasks | Where-Object { !(Test-Sought $_) }).Count
    if ($never) { $pc.missing+="Task IDs that are never looked for, because they are short or plain words: $never" }
  }
  if ([IO.File]::GetLastWriteTimeUtc($snapshot) -lt [DateTime]::UtcNow.AddHours(-1)) { $pc.missing+='The newest task IDs: the snapshot of the viewer is more than an hour old. Open AgentHub, then check again' }
  $pc
}

# ---------- Reading the files ----------
function Read-Strict([Text.Encoding]$coding,[byte[]]$bytes,[int]$at=0,[int]$count=-1) {
  if ($count -lt 0) { $count=$bytes.Length-$at }
  try { $coding.GetString($bytes,$at,$count) } catch { $null }
}
# Text from bytes of unknown coding: UTF-8, or else Windows text. Control letters become spaces, so no line is added.
function Get-Text([byte[]]$bytes,[int]$at=0,[int]$count=-1) {
  $text=Read-Strict $utf8 $bytes $at $count
  if ($null -eq $text) { $text=Read-Strict $win $bytes $at $count }
  $text -replace '[\x00-\x1f\x7f]',' '
}
function Get-Letter([long]$code) { if ($code -lt 32 -or $code -eq 127 -or ($code -ge 0xd800 -and $code -le 0xdfff) -or $code -gt 0x10ffff) {' '} else {[char]::ConvertFromUtf32([int]$code)} }
function Get-Bytes([string]$codes,[string]$mark) { ,[byte[]]@($codes -split [regex]::Escape($mark) | Where-Object { $_ } | ForEach-Object { [Convert]::ToByte($_,16) }) }
# Codes are read as the letters they stand for: \u00e9 \u{e9} \xc3\xa9 \'e9 &eacute; %C3%A9. Line breaks stay, so line numbers do too.
function Read-Codes([string]$text) {
  if ($text.IndexOf('<') -ge 0) { $text=$text -replace '(?<![\\/])<[^<>\n]{1,200}>','' }   # HTML and XML tags can split a name: Snor<b>vald. Not C:\Users\<you>.
  if ($text.IndexOfAny([char[]]'\&%') -ge 0) {
    $text=[regex]::Replace($text,'\\u\{([0-9a-fA-F]{1,6})\}',{param($m) Get-Letter ([Convert]::ToInt64($m.Groups[1].Value,16))})
    $text=[regex]::Replace($text,'\\u([dD][89abAB][0-9a-fA-F]{2})\\u([dD][c-fC-F][0-9a-fA-F]{2})',{param($m) Get-Letter (0x10000+(([Convert]::ToInt32($m.Groups[1].Value,16)-0xd800) -shl 10)+[Convert]::ToInt32($m.Groups[2].Value,16)-0xdc00)})
    $text=[regex]::Replace($text,'\\u([0-9a-fA-F]{4})',{param($m) Get-Letter ([Convert]::ToInt32($m.Groups[1].Value,16))})
    $text=[regex]::Replace($text,'(?:\\x[0-9a-fA-F]{2})+',{param($m) Get-Text (Get-Bytes $m.Value '\x')})
    $text=[regex]::Replace($text,"(?:\\'[0-9a-fA-F]{2})+",{param($m) $win.GetString((Get-Bytes $m.Value "\'")) -replace '[\x00-\x1f\x7f]',' '})   # RTF
    $text=[regex]::Replace($text,'&#?\w{2,8};',{param($m) [Net.WebUtility]::HtmlDecode($m.Value) -replace '[\x00-\x1f\x7f]',' '})
    $text=[regex]::Replace($text,'(?:%[0-9A-Fa-f]{2})+',{param($m) [uri]::UnescapeDataString($m.Value) -replace '[\x00-\x1f\x7f]',' '})
  }
  if ($text -match '[^\x00-\x7f]') {
    $text=$text -replace '[\u00ad\u034f\u180e\u200b-\u200f\u2060-\u2064\ufeff]',''   # Soft hyphens and other letters that do not show.
    # UTF-8 that was read as Windows text and saved again: an e with an accent shows as two letters.
    $text=[regex]::Replace($text,'[\u00c2-\u00f4][^\x00-\x7f\u00c0-\u00ff]{1,3}',{param($m) $fixed=Read-Strict $utf8 ($win.GetBytes($m.Value)); if ($null -ne $fixed -and $fixed.Length -lt $m.Value.Length) {$fixed} else {$m.Value}})
  }
  $text=$text -replace '(\p{L})-(\r?\n)(\p{L}+)','$1$3$2'   # A word broken over two lines. The line break moves after it, so line numbers stay.
  Remove-Accents $text
}
# The text of a file, or $null if it is not text. doubt says why the text may be read wrongly; pieces asks for the readable pieces to be searched too.
function Read-TextFile([byte[]]$bytes) {
  $n=$bytes.Length; $head=$latin.GetString($bytes,0,[Math]::Min(4096,$n)); $ff=[char]0xff; $fe=[char]0xfe
  $wide=if ($head.StartsWith("$ff$fe`0`0",'Ordinal')) { [Text.UTF32Encoding]::new($false,$false,$true),4,4 }
    elseif ($head.StartsWith("`0`0$fe$ff",'Ordinal')) { [Text.UTF32Encoding]::new($true,$false,$true),4,4 }
    elseif ($head -match '^(?:[^\x00]\x00\x00\x00){4,}') { [Text.UTF32Encoding]::new($false,$false,$true),0,4 }
    elseif ($head -match '^(?:\x00\x00\x00[^\x00]){4,}') { [Text.UTF32Encoding]::new($true,$false,$true),0,4 }
    elseif ($head.StartsWith("$ff$fe",'Ordinal')) { [Text.UnicodeEncoding]::new($false,$false,$true),2,2 }
    elseif ($head.StartsWith("$fe$ff",'Ordinal')) { [Text.UnicodeEncoding]::new($true,$false,$true),2,2 }
    elseif ($head -match '^(?:[^\x00]\x00){4,}') { [Text.UnicodeEncoding]::new($false,$false,$true),0,2 }
    elseif ($head -match '^(?:\x00[^\x00]){4,}') { [Text.UnicodeEncoding]::new($true,$false,$true),0,2 }
  if ($wide) {
    if (($n-$wide[1]) % $wide[2]) { return $null }
    $text=Read-Strict $wide[0] $bytes $wide[1]
    if ($null -eq $text) { return $null }
    # Windows text has a zero beside each plain letter. A run of plain letters means it may be something else.
    if ($latin.GetString($bytes) -match '[\x20-\x7e]{6}') { return @{text=$text;doubt='it starts like Windows text but holds plain letters too: both were searched';pieces=$true} }
    return @{text=$text}
  }
  if ($head.StartsWith('%PDF','Ordinal') -or $latin.GetString($bytes) -match '[\x00-\x06\x0e-\x19]') { return $null }
  $text=Read-Strict $utf8 $bytes
  if ($null -ne $text) { return @{text=$text} }
  @{text=$win.GetString($bytes);doubt='read as old Windows text: letters with accents can be read wrongly'}
}
# Readable pieces of a file that is not text, 3 letters or more, one a line: plain letters, UTF-8 with accents, and Windows text (a zero after each letter).
function Get-Pieces([byte[]]$bytes) {
  $short='(?m)^[^\n]{0,2}\n'
  $plain=($latin.GetString($bytes) -replace '[^\x20-\x7e]+',"`n") -replace $short,''
  $accents=(([Text.Encoding]::UTF8.GetString($bytes) -replace '[^\x20-\x7e\u00a0-\ufffc]+',"`n") -replace $short,'') -replace '(?m)^[\x20-\x7e]*(?:\n|\z)',''   # Lines without accents are in $plain already.
  $wide=foreach ($at in 0,1) { if ($bytes.Length -gt $at+1) { ([Text.Encoding]::Unicode.GetString($bytes,$at,($bytes.Length-$at) -band -2) -replace '[^\x20-\x7e\u00c0-\u024f]+',"`n") -replace $short,'' } }
  (@($plain,$accents)+@($wide)) -join "`n"
}
function Test-Picture([string]$path,[byte[]]$b) {
  if ($path -match '\.(png|jpe?g|jfif|gif|bmp|webp|ico|cur|tiff?|heic|heif|avif|jxl|psd)$') { return $true }
  if ($b.Length -lt 12) { return $false }
  $h=$latin.GetString($b,0,12)
  $h.StartsWith("$([char]0x89)PNG") -or $h.StartsWith("$([char]0xff)$([char]0xd8)$([char]0xff)") -or $h.StartsWith('GIF8') -or ($h.StartsWith('RIFF') -and $h.EndsWith('WEBP')) -or $h.StartsWith("II*`0") -or $h.StartsWith("MM`0*") -or $h.Substring(4,4) -eq 'ftyp'
}
function Read-Number([byte[]]$b,[long]$at,[int]$size,[bool]$big) {
  if ($at -lt 0 -or $at+$size -gt $b.Length) { throw 'Past the end.' }
  $v=[long]0; for ($i=0; $i -lt $size; $i++) { $v=$v*256+$b[$(if ($big) {$at+$i} else {$at+$size-1-$i})] }; $v
}
function Expand-Zlib([byte[]]$b,[long]$at,[long]$count) {   # Skips the two-byte zlib start. Stops at 16 MB.
  $in=[IO.Compression.DeflateStream]::new([IO.MemoryStream]::new($b,$at+2,$count-2),[IO.Compression.CompressionMode]::Decompress); $out=[IO.MemoryStream]::new(); $buffer=[byte[]]::new(65536)
  try { while (($got=$in.Read($buffer,0,$buffer.Length)) -gt 0) { $out.Write($buffer,0,$got); if ($out.Length -gt 16MB) { throw 'Too large.' } } } finally { $in.Dispose() }
  ,$out.ToArray()
}
# The text in a picture's EXIF part, and whether it has a GPS part. Throws if it is damaged.
function Read-Exif([byte[]]$b) {
  $big=switch ($latin.GetString($b,0,[Math]::Min(4,$b.Length))) { "II*`0" {$false} "MM`0*" {$true} default { throw 'Not EXIF.' } }
  $texts=@(); $gps=$false; $seen=@{}; $todo=[Collections.Generic.Queue[long]]::new(); $todo.Enqueue((Read-Number $b 4 4 $big))
  $sizes=@{1=1;2=1;3=2;4=4;5=8;6=1;7=1;8=2;9=4;10=8;11=4;12=8}
  while ($todo.Count) {
    $ifd=$todo.Dequeue(); if (!$ifd) { continue }
    if ($seen.ContainsKey($ifd) -or $seen.Count -gt 20) { throw 'Damaged.' }; $seen[$ifd]=1
    $count=Read-Number $b $ifd 2 $big
    for ($i=0; $i -lt $count; $i++) {
      $e=$ifd+2+12*$i; $tag=Read-Number $b $e 2 $big; $type=[int](Read-Number $b ($e+2) 2 $big); $n=Read-Number $b ($e+4) 4 $big
      if (!$sizes.ContainsKey($type)) { continue }
      $size=$sizes[$type]*$n; $at=if ($size -le 4) {$e+8} else {Read-Number $b ($e+8) 4 $big}
      if ($at+$size -gt $b.Length) { throw 'Damaged.' }
      if ($tag -in 0x8769,0xA005,0x8825) { $todo.Enqueue((Read-Number $b ($e+8) 4 $big)) }
      if ($tag -eq 0x8825) { $gps=$true }
      if ($type -eq 2) { $texts+=Get-Text $b $at $size }
      elseif ($tag -ge 0x9C9B -and $tag -le 0x9C9F) { $texts+=[Text.Encoding]::Unicode.GetString($b,$at,$size -band -2) -replace '[\x00-\x1f]',' ' }   # Windows' own title, author and comment.
      elseif ($tag -eq 0x9286 -and $size -gt 8) { $texts+=if ($latin.GetString($b,$at,7) -eq 'UNICODE') { $(if ($big) {[Text.Encoding]::BigEndianUnicode} else {[Text.Encoding]::Unicode}).GetString($b,$at+8,($size-8) -band -2) -replace '[\x00-\x1f]',' ' } else { Get-Text $b ($at+8) ($size-8) } }
    }
    $todo.Enqueue((Read-Number $b ($ifd+2+12*$count) 4 $big))   # The next part, such as the small preview.
  }
  @{texts=$texts;gps=$gps}
}
# The hidden details of a picture: text, GPS, and what could not be read. Only PNG and JPEG are read.
function Read-PictureDetails([byte[]]$b) {
  $d=@{texts=[Collections.Generic.List[string]]::new();gps=$false;unread=[Collections.Generic.List[string]]::new()}
  $h=$latin.GetString($b,0,[Math]::Min(12,$b.Length))
  if ($h.StartsWith("$([char]0x89)PNG")) {
    $at=8
    while ($true) {
      if ($at+12 -gt $b.Length) { $d.unread.Add('a damaged part'); break }
      $len=Read-Number $b $at 4 $true; $type=$latin.GetString($b,$at+4,4); $data=$at+8
      $label=if ($type -cmatch '^[A-Za-z]{4}$') {"a part called $type"} else {'a damaged part'}
      if ($len -gt $b.Length-$data-4) { $d.unread.Add('a damaged part'); break }
      try {
        if ($type -ceq 'tEXt') { $d.texts.Add((Get-Text $b $data $len)) }
        elseif ($type -ceq 'zTXt') { $k=[Array]::IndexOf($b,[byte]0,[int]$data,[int]$len); if ($k -lt 0) { throw }; $d.texts.Add((Get-Text $b $data ($k-$data))+' '+(Get-Text (Expand-Zlib $b ($k+2) ($data+$len-$k-2)))) }
        elseif ($type -ceq 'iTXt') {
          $k=[Array]::IndexOf($b,[byte]0,[int]$data,[int]$len); $l=[Array]::IndexOf($b,[byte]0,[int]($k+3),[int]($data+$len-$k-3)); $t=[Array]::IndexOf($b,[byte]0,[int]($l+1),[int]($data+$len-$l-1))
          if ($k -lt 0 -or $l -lt 0 -or $t -lt 0) { throw }
          $words=if ($b[$k+1]) { Expand-Zlib $b ($t+1) ($data+$len-$t-1) } else { ,[byte[]]$b[($t+1)..($data+$len-1)] }
          $d.texts.Add((Get-Text $b $data ($t-$data))+' '+(Get-Text $words))
        }
        elseif ($type -ceq 'eXIf') { $x=Read-Exif ([byte[]]$b[$data..($data+$len-1)]); $x.texts | ForEach-Object { $d.texts.Add($_) }; if ($x.gps) { $d.gps=$true } }
        elseif ($type -cnotmatch '^(IHDR|PLTE|IDAT|IEND|tRNS|gAMA|cHRM|sRGB|iCCP|sBIT|bKGD|hIST|pHYs|sPLT|tIME|acTL|fcTL|fdAT|cICP|mDCv|cLLi|oFFs|pCAL|sCAL|sTER)$') { $d.unread.Add($label) }
      } catch { $d.unread.Add("$label that could not be read") }
      $at=$data+$len+4
      if ($type -ceq 'IEND') { if ($at -lt $b.Length) { $d.unread.Add('data after the end of the picture') }; break }
    }
  } elseif ($h.StartsWith("$([char]0xff)$([char]0xd8)")) {
    $at=2
    while ($true) {
      if ($at+2 -gt $b.Length -or $b[$at] -ne 0xff) { $d.unread.Add('a damaged part'); break }
      $m=$b[$at+1]
      if ($m -eq 0xff) { $at++; continue }
      if ($m -eq 0xd9) { if ($at+2 -lt $b.Length) { $d.unread.Add('data after the end of the picture') }; break }
      if ($m -eq 0x01 -or ($m -ge 0xd0 -and $m -le 0xd8)) { $at+=2; continue }
      if ($at+4 -gt $b.Length) { $d.unread.Add('a damaged part'); break }
      $size=(Read-Number $b ($at+2) 2 $true)-2; $data=$at+4
      if ($size -lt 0 -or $data+$size -gt $b.Length) { $d.unread.Add('a damaged part'); break }
      $start=$latin.GetString($b,$data,[Math]::Min($size,40))
      try {
        if ($m -eq 0xe1 -and $start.StartsWith("Exif`0")) { $x=Read-Exif ([byte[]]$b[($data+6)..($data+$size-1)]); $x.texts | ForEach-Object { $d.texts.Add($_) }; if ($x.gps) { $d.gps=$true } }
        elseif ($m -eq 0xe1 -and $start.StartsWith('http://ns.adobe.com/')) { $d.texts.Add((Get-Text $b $data $size)) }   # XMP
        elseif ($m -eq 0xfe) { $d.texts.Add((Get-Text $b $data $size)) }   # a comment
        elseif (!($m -in 0xe0,0xe2,0xee,0xda,0xdb,0xdd -or ($m -ge 0xc0 -and $m -le 0xcf))) { $d.unread.Add($(if ($m -ge 0xe0 -and $m -le 0xef) {"a part called APP$($m-0xe0)"} else {'a part of an unknown kind'})) }
      } catch { $d.unread.Add('EXIF details that could not be read') }
      $at=$data+$size
      if ($m -eq 0xda) {   # The picture itself, up to the next marker that is not part of it.
        while ($true) {
          $at=[Array]::IndexOf($b,[byte]0xff,[int]$at)
          if ($at -lt 0 -or $at+1 -ge $b.Length) { $at=$b.Length; break }
          if ($b[$at+1] -eq 0 -or ($b[$at+1] -ge 0xd0 -and $b[$at+1] -le 0xd7)) { $at+=2 } else { break }
        }
      }
    }
  } elseif ($h.StartsWith("II*`0") -or $h.StartsWith("MM`0*")) {   # A TIFF file is itself built like EXIF.
    try { $x=Read-Exif $b; $x.texts | ForEach-Object { $d.texts.Add($_) }; if ($x.gps) { $d.gps=$true } } catch { $d.unread.Add('TIFF details that could not be read') }
  } elseif ($h.StartsWith('RIFF') -and $h.EndsWith('WEBP')) {
    $at=12
    while ($at+8 -le $b.Length) {
      $type=$latin.GetString($b,$at,4); $len=Read-Number $b ($at+4) 4 $false; $data=$at+8
      $label=if ($type -cmatch '^[A-Za-z0-9 ]{4}$') {"a part called $($type.Trim())"} else {'a damaged part'}
      if ($len -gt $b.Length-$data) { $d.unread.Add('a damaged part'); break }
      try {
        if ($type -ceq 'EXIF') { $from=$data; if ($len -ge 6 -and $latin.GetString($b,$data,6) -ceq "Exif`0`0") { $from+=6 }; $x=Read-Exif ([byte[]]$b[$from..($data+$len-1)]); $x.texts | ForEach-Object { $d.texts.Add($_) }; if ($x.gps) { $d.gps=$true } }
        elseif ($type -ceq 'XMP ') { $d.texts.Add((Get-Text $b $data $len)) }
        elseif ($type -cnotmatch '^(VP8 |VP8L|VP8X|ALPH|ANIM|ANMF|ICCP)$') { $d.unread.Add($label) }
      } catch { $d.unread.Add("$label that could not be read") }
      $at=$data+$len+($len % 2)
    }
  } elseif ($h.StartsWith('GIF8') -and $b.Length -ge 13) {
    $at=13; if ($b[10] -band 0x80) { $at+=3*(1 -shl (($b[10] -band 7)+1)) }
    while ($true) {
      if ($at -ge $b.Length) { $d.unread.Add('a damaged part'); break }
      $kind=$b[$at]
      if ($kind -eq 0x3b) { if ($at+1 -lt $b.Length) { $d.unread.Add('data after the end of the picture') }; break }
      if ($kind -eq 0x21 -and $at+1 -lt $b.Length) {   # An extension, in blocks of up to 255 bytes. A comment can be cut anywhere, so the blocks are joined.
        $label=$b[$at+1]; $at+=2; $parts=[Collections.Generic.List[byte]]::new()
        while ($at -lt $b.Length -and $b[$at] -ne 0) { $n=$b[$at]; if ($at+1+$n -gt $b.Length) { break }; $parts.AddRange([byte[]]$b[($at+1)..($at+$n)]); $at+=1+$n }
        if ($at -ge $b.Length) { $d.unread.Add('a damaged part'); break }
        $at++
        if ($label -in 0xfe,0x01,0xff) { $d.texts.Add((Get-Text $parts.ToArray())) }   # a comment, plain text, or an application's part such as XMP
        elseif ($label -ne 0xf9) { $d.unread.Add('a part of an unknown kind') }
      } elseif ($kind -eq 0x2c -and $at+10 -le $b.Length) {   # A picture: its own colours, then its blocks.
        $flags=$b[$at+9]; $at+=10; if ($flags -band 0x80) { $at+=3*(1 -shl (($flags -band 7)+1)) }
        $at++
        while ($at -lt $b.Length -and $b[$at] -ne 0) { $at+=1+$b[$at] }
        $at++
      } else { $d.unread.Add('a damaged part'); break }
    }
  } elseif (!$h.StartsWith('BM')) { $d.unread.Add('the hidden details of this kind of picture are not read') }
  $d
}

function Hide-Path([string]$path) {
  $path=Read-Codes $path
  foreach ($rule in $script:rules) { $path=$rule.find.Replace($path,{param($m) if ($rule.ordinary.IsMatch($m.Value)) {$m.Value} else {"[$($rule.kind)]"}}) }
  $path
}
# $script:outer is the real path of the file being read. Items are kept apart by real path: two names look the same once they are hidden.
function Add-Finding([string]$shown,[string]$path,$line,[int]$last,[string]$kind) {
  $key="$path|$line|$kind"; $item=$script:seen[$key]
  if ($item) { if ($script:again) { return } }
  else { $item=[pscustomobject]@{outer=$script:outer;inside=($path -cne $script:outer);file=$shown;line=$line;last=$last;kind=$kind;count=0}; $script:seen[$key]=$item; $script:found.Add($item) }
  $item.count++; $item.last=[Math]::Max($item.last,$last)
}
function Add-NotChecked([string]$shown,[string]$why) {
  if (!$script:openSeen) { $script:openSeen=[Collections.Generic.HashSet[string]]::new() }
  if ($script:openSeen.Add("$($script:outer)|$shown|$why")) { $script:notChecked.Add([pscustomobject]@{outer=$script:outer;file=$shown;why=$why}) }
}
function Search-Rules([string]$shown,[string]$path,[string]$text,[string]$where) {
  foreach ($rule in $script:rules) {
    $at=0; $line=1
    try {
      foreach ($m in $rule.find.Matches($text)) {
        if ($rule.ordinary.IsMatch($m.Value)) { continue }
        $line+=$text.Substring($at,$m.Index-$at).Split("`n").Count-1; $at=$m.Index
        Add-Finding $shown $path $(if ($where) {$where} else {$line}) ($line+$m.Value.Split("`n").Count-1) $rule.kind
      }
    } catch {
      if ($_.Exception.GetBaseException() -isnot [Text.RegularExpressions.RegexMatchTimeoutException]) { throw }
      Add-NotChecked $shown "$($rule.kind): the search took too long"
    }
  }
}
# Searches the text with its codes read, and as it is: a code such as \x can also be a folder name, as in C:\xabc.
function Search-Text([string]$shown,[string]$path,[string]$text,[string]$where) {   # $where is shown when there is no line number.
  $read=Read-Codes $text; $plain=Remove-Accents $text
  $script:again=$false; Search-Rules $shown $path $read $where
  if ($plain -cne $read) { $script:again=$true; try { Search-Rules $shown $path $plain $where } finally { $script:again=$false } }
}
# The parts of an email or a saved web page that are coded as base64 or quoted-printable, each read as a file of its own.
function Search-Mime([string]$path,[string]$text,[int]$depth) {
  if ($depth -ge 3) { Add-NotChecked (Hide-Path $path) 'parts nested too deep'; return }
  $k=0
  foreach ($m in [regex]::Matches($text,'(?ims)^content-transfer-encoding:[ \t]*"?([\w-]+)[^\r\n]*\r?\n(?:[^\r\n]+\r?\n)*?\r?\n(.*?)(?=^--|\z)')) {
    $how=$m.Groups[1].Value.ToLowerInvariant(); $body=$m.Groups[2].Value; $k++; $part="$path!part$k"
    if ($how -eq 'base64') {
      $bytes=try { [Convert]::FromBase64String(($body -replace '\s','')) } catch { $null }
      if ($null -eq $bytes) { Add-NotChecked (Hide-Path $part) 'a part coded as base64 that could not be read' } else { Search-File $part $bytes ($depth+1) }
    } elseif ($how -eq 'quoted-printable') {
      $raw=[regex]::Replace(($body -replace '=\r?\n',''),'=([0-9A-Fa-f]{2})',{param($x) [string][char][Convert]::ToByte($x.Groups[1].Value,16)})
      Search-File $part ($latin.GetBytes($raw)) ($depth+1)
    } elseif ($how -notin '7bit','8bit','binary') { Add-NotChecked (Hide-Path $part) 'a part in a coding that is not read' }
  }
}
function Search-File([string]$path,[byte[]]$bytes,[int]$depth=0) {
  $shown=Hide-Path $path
  Search-Text $shown $path $path 'file name'
  if ($path -match $dataFiles) { Add-Finding $shown $path 'whole file' 0 'data file' }
  if ($path -match $keyFiles) { Add-Finding $shown $path 'whole file' 0 'key or password' }
  if (!$bytes.Length) { return }
  if ($bytes.Length -ge 4 -and $bytes[0] -eq 0x50 -and $bytes[1] -eq 0x4b -and $bytes[2] -in 3,5) { Search-Zip $path $shown $bytes $depth; return }   # zip, Word, Excel, PowerPoint, OpenDocument
  $picture=Test-Picture $path $bytes
  $read=if (!$picture) { Read-TextFile $bytes }
  if ($read) {
    Search-Text $shown $path $read.text ''
    if ($read.doubt) { Add-NotChecked $shown $read.doubt }
    if ($read.pieces) { Search-Text $shown $path (Get-Pieces $bytes) 'inside the file' }
    if ($path -match '\.sql$' -and $read.text -match $sqlRows) { Add-Finding $shown $path 'whole file' 0 'data file' }
    if ($read.text -match '(?im)^content-transfer-encoding:') { Search-Mime $path $read.text $depth }
    if ($path -match '\.svg$') { Add-NotChecked $shown 'picture: open it and look. Only its written text was searched' }
    elseif ($read.text -match $pictureCode) { Add-NotChecked $shown 'a picture or file is stored inside it as code: open it and look' }
    return
  }
  Search-Text $shown $path (Get-Pieces $bytes) 'inside the file'
  if (!$picture) { Add-NotChecked $shown 'not a text file: only its readable pieces were searched'; return }
  $details=Read-PictureDetails $bytes
  foreach ($text in $details.texts) { Search-Text $shown $path $text 'in the picture details' }
  if ($details.gps) { Add-Finding $shown $path 'in the picture details' 0 'location (GPS)' }
  foreach ($why in $details.unread) { Add-NotChecked $shown "picture details: $why. Only its readable pieces were searched" }
  $copy=Join-Path ([IO.Path]::GetTempPath()) "agenthub-picture-$([guid]::NewGuid()).img"   # Windows reads the text from a file: a copy of the commit's own bytes.
  try { [IO.File]::WriteAllBytes($copy,$bytes); Search-Text $shown $path (Read-Picture $copy) 'in the picture'; Add-NotChecked $shown 'picture: open it and look. Windows read the text it could' }
  catch { Add-NotChecked $shown 'picture: open it and look. Windows could not read its text' }
  finally { Remove-Item -LiteralPath $copy -Force -ErrorAction SilentlyContinue }
}
# The zip's own list of files, read as the zip says: names in code page 437 unless marked UTF-8, Info-ZIP's Unicode names
# and comments (extra fields 0x7075 and 0x6375), each file's comment, the zip's comment, and the Zip64 end. Throws if it is damaged.
function Read-ZipDirectory([byte[]]$b) {
  $raw=$latin.GetString($b); $end=$raw.LastIndexOf("PK$([char]5)$([char]6)",[StringComparison]::Ordinal)
  if ($end -lt 0 -or $end+22 -gt $b.Length) { throw 'No end.' }
  $n=Read-Number $b ($end+20) 2 $false
  if ($n) { [pscustomobject]@{kind='comment';text=(Get-Text $b ($end+22) ([Math]::Min($n,$b.Length-$end-22)))} }
  $count=Read-Number $b ($end+10) 2 $false; $at=Read-Number $b ($end+16) 4 $false
  if ($count -eq 0xffff -or $at -eq 4294967295) {
    $lock=$end-20; if ($lock -lt 0 -or $raw.Substring($lock,4) -cne "PK$([char]6)$([char]7)") { throw 'No Zip64 end.' }
    $z=Read-Number $b ($lock+8) 8 $false; if ($z+56 -gt $b.Length -or $raw.Substring($z,4) -cne "PK$([char]6)$([char]6)") { throw 'No Zip64 end.' }
    $count=Read-Number $b ($z+32) 8 $false; $at=Read-Number $b ($z+48) 8 $false
  }
  for ($i=0; $i -lt $count; $i++) {
    if ($at+46 -gt $b.Length -or $raw.Substring($at,4) -cne "PK$([char]1)$([char]2)") { throw 'Damaged.' }
    $flags=Read-Number $b ($at+8) 2 $false; $name=Read-Number $b ($at+28) 2 $false; $extra=Read-Number $b ($at+30) 2 $false; $note=Read-Number $b ($at+32) 2 $false
    $start=$at+46; if ($start+$name+$extra+$note -gt $b.Length) { throw 'Damaged.' }
    $coding=if ($flags -band 0x800) {$utf8} else {$dos}
    $text=Read-Strict $coding $b $start $name; if ($null -eq $text) { $text=Get-Text $b $start $name }
    [pscustomobject]@{kind='name';text=$text}
    if ($note) { $text=Read-Strict $coding $b ($start+$name+$extra) $note; if ($null -eq $text) { $text=Get-Text $b ($start+$name+$extra) $note }; [pscustomobject]@{kind='comment';text=$text} }
    $x=$start+$name; $last=$x+$extra
    while ($x+4 -le $last) {
      $id=Read-Number $b $x 2 $false; $size=Read-Number $b ($x+2) 2 $false; if ($x+4+$size -gt $last) { throw 'Damaged.' }
      if ($id -in 0x7075,0x6375 -and $size -gt 5) { [pscustomobject]@{kind=$(if ($id -eq 0x7075) {'name'} else {'comment'});text=(Get-Text $b ($x+9) ($size-5))} }
      $x+=4+$size
    }
    $at=$start+$name+$extra+$note
  }
}
function Search-Zip([string]$path,[string]$shown,[byte[]]$bytes,[int]$depth) {
  if ($depth -ge 3) { Add-NotChecked $shown 'zip files nested too deep'; return }
  $locked=[regex]::IsMatch($latin.GetString($bytes),'PK\x01\x02.{4}[\x01\x03\x05\x07\x09\x0b\x0d\x0f]','Singleline')
  if ($locked) { Add-NotChecked $shown 'zip locked: only its file names were searched' }
  try { $zip=[IO.Compression.ZipArchive]::new([IO.MemoryStream]::new($bytes)) } catch { $zip=$null; Add-NotChecked $shown 'zip that could not be opened' }
  $known=[Collections.Generic.HashSet[string]]::new([string[]]@(if ($zip) { $zip.Entries | ForEach-Object FullName }))
  try {
    foreach ($item in @(Read-ZipDirectory $bytes)) {
      if ($item.kind -eq 'comment') { Search-Text $shown $path $item.text 'zip comment' }
      elseif (!$known.Contains($item.text)) { $inside="$path!$($item.text)"; Search-Text (Hide-Path $inside) $inside $inside 'file name' }   # A name .NET read another way.
    }
  } catch { Add-NotChecked $shown "the zip's own list of names and comments could not be read" }
  if (!$zip) { return }
  try {
    foreach ($entry in $zip.Entries) {
      $inside="$path!$($entry.FullName)"
      if (!$entry.Name) { Search-Text (Hide-Path $inside) $inside $inside 'file name'; continue }   # A folder in the zip.
      if ($locked) { Search-File $inside @() $depth; continue }
      if ($entry.Length -gt $maxBytes) { Add-NotChecked (Hide-Path $inside) 'too large'; continue }
      $copy=[IO.MemoryStream]::new(); $stream=$entry.Open()
      try { $stream.CopyTo($copy) } finally { $stream.Dispose() }
      Search-File $inside $copy.ToArray() ($depth+1)   # Word, PowerPoint and OpenDocument split names over tags. Read-Codes takes the tags out.
    }
  } catch [IO.InvalidDataException] { Add-NotChecked $shown 'zip with a damaged file' } finally { $zip.Dispose() }
}

# Checks every file of the commit, read from Git itself and not from the folder, so a filter cannot show the check other text. Then the commit message.
# The files that .gitattributes marks in one of these ways. Pathspec magic needs the plain pathspecs.
function Get-Marked([string]$folder,[string[]]$marks) {
  $start=New-GitStart $folder (@('ls-files','-z')+$marks); $start.Arguments=$start.Arguments.Replace(' --literal-pathspecs','')
  $marked=[Collections.Hashtable]::new([StringComparer]::Ordinal); foreach ($path in ((Invoke-Start $start) -split "`0" | Where-Object { $_ })) { $marked[$path]=$true }; $marked
}
function Search-Commit([string]$folder,$rules,$upload) {
  $script:rules=$rules; $script:found=[Collections.Generic.List[object]]::new(); $script:notChecked=[Collections.Generic.List[object]]::new(); $script:seen=[Collections.Hashtable]::new([StringComparer]::Ordinal); $script:openSeen=$null
  $files=@{}
  # Files that Git LFS stores: the commit holds only a note of where they are.
  $lfs=Get-Marked $folder ':(attr:filter=lfs)'
  $pointer=[regex]'version https?://(?:git-lfs|hawser|git-media)'   # Wider than what Git LFS reads in the first 1,024 bytes. The file is searched too, in case it only looks like a pointer.
  $run=[Diagnostics.Process]::Start((New-GitStart $folder 'cat-file','--batch'))
  try {
    $problem=$run.StandardError.ReadToEndAsync(); $ask=$run.StandardInput.BaseStream; $answer=$run.StandardOutput.BaseStream
    # .NET may start Git's input with the console's byte order mark, as code page 65001 does. An empty first request takes it, and Git answers it with one line.
    $ask.WriteByte(10); $ask.Flush(); if ((Read-Line $answer) -notmatch ' missing$') { throw 'Git did not answer as expected.' }
    foreach ($row in ((Invoke-Git $folder 'ls-tree','-r','-z','--full-tree','HEAD') -split "`0" | Where-Object { $_ })) {
      $tab=$row.IndexOf("`t"); $mode,$type,$id=$row.Substring(0,$tab).Split(' '); $path=$row.Substring($tab+1)
      $files[$path]=$true; $script:outer=$path
      if ($type -ne 'blob') { Search-File $path @(); Add-NotChecked (Hide-Path $path) 'a link to another repository: not checked'; continue }
      $line=[Text.Encoding]::ASCII.GetBytes("$id`n"); $ask.Write($line,0,$line.Length); $ask.Flush()
      $head=Read-Line $answer
      if ($head -notmatch ' blob (\d+)$') { throw 'Git did not give a file.' }
      $size=[long]$Matches[1]
      if ($size -gt $maxBytes) { [void](Read-Exact $answer ($size+1) $true); Search-File $path @(); Add-NotChecked (Hide-Path $path) 'too large: only its name was checked'; continue }
      $bytes=Read-Exact $answer $size; [void](Read-Exact $answer 1)
      if ($upload.endings[$path]) {
        $kept=$latin.GetString($bytes); $here=$latin.GetString([IO.File]::ReadAllBytes("$folder\$path"))
        if ($kept.Contains("`r`n") -and [string]::Equals($kept.Replace("`r`n","`n"),$here.Replace("`r`n","`n"))) { $upload.endings.Remove($path) }
      }
      if ($lfs[$path] -or $pointer.IsMatch($latin.GetString($bytes,0,[Math]::Min($size,1024)))) { Add-NotChecked (Hide-Path $path) 'stored with Git LFS, its contents are not read' }
      Search-File $path $bytes 0
      if ($mode -eq '120000') { Add-NotChecked (Hide-Path $path) 'a link to another place: only where it points was searched' }
    }
    $run.StandardInput.Close(); if (!$run.WaitForExit($answerLimit)) { throw 'Git took too long.' }; $null=$problem.Result
    if ($run.ExitCode) { throw 'Git could not give the files.' }
  } finally { Stop-Git $run; $run.Dispose() }
  $script:outer=$about; Search-Text $about $about $upload.message ''
  $more='(extra lines in the commit)'; Search-Text $more $more $upload.extra ''
  if ($upload.odd) { Add-NotChecked $about 'the commit has lines that Git does not show. Read them with: git cat-file commit HEAD' }
  @{files=$files;found=$script:found;notChecked=$script:notChecked}
}
# Reads what is there, up to $size bytes. A git program that never answers must not hold the check for ever.
function Read-Some([IO.Stream]$stream,[byte[]]$bytes,[int]$at,[int]$size) {
  $read=$stream.ReadAsync($bytes,$at,$size); if (!$read.Wait($answerLimit)) { throw 'Git took too long.' }
  if ($read.Result -le 0) { throw 'Git stopped.' }; $read.Result
}
function Read-Line([IO.Stream]$stream) {
  $line=[Collections.Generic.List[byte]]::new(); $byte=[byte[]]::new(1)
  while ($true) { [void](Read-Some $stream $byte 0 1); if ($byte[0] -eq 10) { break }; $line.Add($byte[0]) }
  [Text.Encoding]::ASCII.GetString($line.ToArray())
}
function Read-Exact([IO.Stream]$stream,[long]$size,[bool]$drop) {   # $drop reads past bytes without keeping them.
  $bytes=[byte[]]::new($(if ($drop) {[Math]::Min($size,65536)} else {$size})); $at=0
  while ($at -lt $size) {
    $at+=if ($drop) { Read-Some $stream $bytes 0 ([Math]::Min($bytes.Length,$size-$at)) } else { Read-Some $stream $bytes $at ($size-$at) }
  }
  if (!$drop) { ,$bytes }
}

# ---------- The prepared commit ----------
# Read as UTF-8: PowerShell's own way of reading a program breaks names with accents. $index is another copy of Git's list of files.
# The commit-graph file is left alone: a changed one can give a commit another parent, and so make it look public.
# Git's file watcher is left alone too: Git would start one that goes on running after the check.
function New-GitStart([string]$folder,[string[]]$words,[string]$index) {
  $start=[Diagnostics.ProcessStartInfo]::new(@(Get-Command git -CommandType Application)[0].Source,"-c core.commitGraph=false -c core.fsmonitor=false --no-optional-locks --literal-pathspecs $(@($words | ForEach-Object { '"'+$_+'"' }) -join ' ')")
  $start.WorkingDirectory=$folder; $start.UseShellExecute=$false; $start.CreateNoWindow=$true; $start.RedirectStandardInput=$true
  # Git settings in the environment could point Git at another clone, index, object store or settings file. All are cleared.
  foreach ($name in @($start.EnvironmentVariables.Keys)) { if ($name -like 'GIT_*') { $start.EnvironmentVariables.Remove($name) } }
  $start.EnvironmentVariables['GIT_NO_REPLACE_OBJECTS']='1'
  if ($index) { $start.EnvironmentVariables['GIT_INDEX_FILE']=$index }
  $start.RedirectStandardOutput=$true; $start.StandardOutputEncoding=[Text.Encoding]::UTF8; $start.RedirectStandardError=$true
  $start
}
# Stops a git call that is still running, with the programs it started: git.exe is only the starter of the real one.
function Stop-Git([Diagnostics.Process]$run) {
  if ($run.HasExited) { return }
  $ErrorActionPreference='Continue'; & "$env:SystemRoot\System32\taskkill.exe" /T /F /PID $run.Id 2>$null | Out-Null; [void]$run.WaitForExit(5000)
}
# What Git says, or a stop. With -Quiet, $null when Git fails. $wait is in milliseconds.
function Invoke-Start([Diagnostics.ProcessStartInfo]$start,[switch]$Quiet,[int]$wait=$gitLimit) {
  $run=[Diagnostics.Process]::Start($start)
  try {
    $run.StandardInput.Close(); $problem=$run.StandardError.ReadToEndAsync(); $said=$run.StandardOutput.ReadToEndAsync()
    if (!$run.WaitForExit($wait)) { throw 'Git took too long.' }
    $run.WaitForExit(); $null=$problem.Result
    if ($run.ExitCode) { if ($Quiet) { return $null }; throw "Git could not do: $($start.Arguments.Split(' ')[6])" }
    $said.Result
  } finally { Stop-Git $run; $run.Dispose() }
}
function Invoke-Git([string]$folder,[string[]]$words,[string]$index,[switch]$Quiet) { Invoke-Start (New-GitStart $folder $words $index) -Quiet:$Quiet }

# owner/repo of a GitHub address, or '' if it is not one. Letters are compared one by one, in plain ASCII only, so a look-alike such as a dotted capital I is refused.
function Get-GitHubRepo([string]$address) {
  if ($address -cnotmatch '^(?:https://(?:[^@/\s]+@)?([A-Za-z0-9.-]+)/|ssh://git@([A-Za-z0-9.-]+)(?::22)?/|git@([A-Za-z0-9.-]+):)([A-Za-z0-9_.-]+)/([A-Za-z0-9_.-]+?)(?:\.git)?/?$') { return '' }
  $hostName="$($Matches[1])$($Matches[2])$($Matches[3])"; $owner=$Matches[4]; $repo=$Matches[5]
  if ($hostName.ToLowerInvariant() -cne 'github.com' -or "$owner/$repo" -cmatch '(^|/)\.|\.\.') { return '' }
  "$owner/$repo"
}
# The commit IDs at the tips of GitHub's branches, as GitHub itself says now. Read only and signed out, with no Git settings from
# this PC or the clone, so no rule can send the question somewhere else. Throws if GitHub cannot be reached.
function Get-GitHubTips([string]$address) {
  $empty=Join-Path ([IO.Path]::GetTempPath()) "agenthub-github-$([guid]::NewGuid())"; [void](New-Item -ItemType Directory $empty); $none=Join-Path $empty 'none'; [IO.File]::WriteAllText($none,'')
  try {
    $start=New-GitStart $empty '-c','credential.helper=','-c','http.followRedirects=false','ls-remote','--heads',$address
    $set=@{GIT_CONFIG_NOSYSTEM='1';GIT_CONFIG_GLOBAL=$none;GIT_TERMINAL_PROMPT='0';GCM_INTERACTIVE='never';GIT_ASKPASS='';SSH_ASKPASS='';GIT_CEILING_DIRECTORIES=(Split-Path $empty)}
    foreach ($name in $set.Keys) { $start.EnvironmentVariables[$name]=$set[$name] }
    @((Invoke-Start $start -wait $answerLimit) -split "`n" | ForEach-Object { if ($_ -match '^([0-9a-f]{40,64})\trefs/heads/') { $Matches[1] } })
  } finally {   # A program that was just stopped can hold the folder a moment longer.
    for ($try=0; $try -lt 25 -and (Test-Path -LiteralPath $empty); $try++) { if ($try) { Start-Sleep -Milliseconds 200 }; Remove-Item -LiteralPath $empty -Recurse -Force -ErrorAction SilentlyContinue }
  }
}
# What the prepared commit adds to the one before it, or the problem that stops the check.
# changes: file -> $null when all of it is new, else for each added part its first and last line, and whether lines were only taken out there.
function Read-Upload([string]$folder) {
  if (!$folder -or !(Test-Path -LiteralPath "$folder\.git")) { return @{problem='this is not the top folder of a Git clone with a prepared commit'} }
  # Replace refs and grafts make Git show other objects or parents in place of the real ones. The check ignores replace refs, but refuses both.
  if ((Invoke-Git $folder 'for-each-ref','refs/replace/') -or (Test-Path -LiteralPath ([IO.Path]::Combine($folder,(Invoke-Git $folder 'rev-parse','--git-path','info/grafts').Trim())))) {
    return @{problem='this clone tells Git to show other objects in place of the real ones (refs/replace or info/grafts). Clone the public repository again'}
  }
  # Git can compare another folder than this one with the commit.
  if ($null -ne (Invoke-Git $folder 'config','--get-all','core.worktree' -Quiet)) { return @{problem='this clone tells Git to use the files of another folder (core.worktree). Clone the public repository again'} }
  # The list is about one commit. A file that is changed, extra, ignored or left out here would make it a list about something else.
  $rows=@((Invoke-Git $folder 'status','--porcelain','-z','--ignored','--untracked-files=all','--ignore-submodules=none') -split "`0")
  # Git's quick look trusts the size and time of each file. A new list, made from the commit, has neither, so Git reads every file.
  $list=Join-Path ([IO.Path]::GetTempPath()) "agenthub-index-$([guid]::NewGuid())"
  try {
    [void](Invoke-Git $folder 'read-tree','HEAD' $list)
    $rows+=(Invoke-Git $folder 'status','--porcelain','-z','--untracked-files=no','--ignore-submodules=none' $list) -split "`0"
  } finally { Remove-Item -LiteralPath $list -Force -ErrorAction SilentlyContinue }
  # Git always finds a file changed that is marked as text but has CRLF in the commit, also in a clean clone. Search-Commit compares such a file itself, all but its line endings.
  $endings=[Collections.Hashtable]::new([StringComparer]::Ordinal); $text=if ($rows -clike ' M *') { Get-Marked $folder ':(attr:text)',':(attr:!text eol=crlf)',':(attr:!text eol=lf)' } else { @{} }
  $differs=@((Invoke-Git $folder 'ls-files','-v','-z') -split "`0" | Where-Object { $_ -and $_[0] -cne 'H' }).Count
  foreach ($row in $rows | Where-Object { $_ }) { if ($row -clike ' M *' -and $text[$row.Substring(3)]) { $endings[$row.Substring(3)]=$true } else { $differs=1 } }
  if ($differs) { return @{problem=$unlike} }
  # The upload goes to origin. Its addresses as they are set, and as Git uses them after its rewriting rules, must all be one GitHub repository.
  $lines={ param($said) @("$said" -split "`n" | ForEach-Object { $_.Trim() } | Where-Object { $_ }) }
  $set=@(@(& $lines (Invoke-Git $folder 'config','--get-all','remote.origin.url' -Quiet))+@(& $lines (Invoke-Git $folder 'config','--get-all','remote.origin.pushurl' -Quiet)))
  $used=@(@(& $lines (Invoke-Git $folder 'remote','get-url','--all','origin' -Quiet))+@(& $lines (Invoke-Git $folder 'remote','get-url','--push','--all','origin' -Quiet)))
  $repos=@(@($set)+@($used) | ForEach-Object { Get-GitHubRepo $_ })
  if (!$set.Count -or !$used.Count -or $repos -contains '' -or @($repos | ForEach-Object { $_.ToLowerInvariant() } | Sort-Object -Unique).Count -ne 1) {
    return @{problem='this clone is not set to one github.com address: origin must be https://github.com/<owner>/<repo>, as it is set and as Git uses it. Clone the public repository again'}
  }
  $upload=@{commit=(Invoke-Git $folder 'rev-parse','HEAD').Trim();where=($set[0] -replace '^(https://)[^@/\s]+@','$1[sign-in part hidden]@');changes=@{$about=$null};extra='';odd=$false;endings=$endings}
  # The names and the message are searched as git log shows them. All other lines are searched as they are: every line that is not exactly one
  # that Git writes first, what comes after a zero byte, where Git stops reading, and all of it if an encoding line can make git log show other text.
  $shown,$hidden=(Invoke-Git $folder 'cat-file','commit','HEAD') -split "`0",2; $header=($shown -split "`n`n",2)[0]; $who='[^\n<>]*<[^\n<>]*> [0-9]+ [+-][0-9]{4}\n'
  $more="$($header.TrimEnd("`n"))`n" -creplace "\Atree [0-9a-f]{40,64}\n(?:parent [0-9a-f]{40,64}\n)*author ${who}committer $who",''
  $upload.odd=$hidden -or $more -cnotmatch '\A(?:encoding [^\n]*\n|gpgsig [^\n]*\n(?: [^\n]*\n)*)*\z'
  $upload.extra="$(if ($more -cmatch '(?m)^encoding ') {$shown} else {$more})$hidden"
  $parents=@([regex]::Matches($header,'(?m)^parent (\w+)') | ForEach-Object { $_.Groups[1].Value })   # git log hides these in a shallow clone.
  if ($parents.Count -gt 1) { return @{problem='this commit joins two lines of work. Prepare one commit on top of the public one'} }
  if ($parents.Count) {
    $upload.before=$parents[0]
    if ($null -eq (Invoke-Git $folder 'cat-file','-e',"$($parents[0])^{commit}" -Quiet)) { return @{problem='the commit before this one is not in the clone. Make a full clone, without --depth'} }
    # Already public means on GitHub's branches as GitHub shows them now. What this clone remembers can be wrong: else the private
    # details of a commit that was never uploaded would be counted as already public.
    try { $tips=@(Get-GitHubTips "https://github.com/$($repos[0]).git") } catch { return @{problem="GitHub could not be reached, or it does not show this repository, at $($upload.where). Without it the commit before this one cannot be confirmed as public. Try again when GitHub can be reached"} }
    $public=$false
    foreach ($tip in $tips) { if ($null -ne (Invoke-Git $folder 'merge-base','--is-ancestor',$parents[0],$tip -Quiet)) { $public=$true; break } }
    if (!$public -and @($tips | Where-Object { $null -eq (Invoke-Git $folder 'cat-file','-e',"$_^{commit}" -Quiet) }).Count) {
      return @{problem="GitHub's branches at $($upload.where) have commits this clone does not have, so it cannot tell whether the commit before this one is public. Fetch, and prepare the upload again"}
    }
    if (!$public) { return @{problem="the commit before this one is not on GitHub's branches at $($upload.where), as GitHub shows them now. Prepare one commit on top of the public one"} }
  }
  $upload.message=Invoke-Git $folder 'log','-1','--encoding=UTF-8','--format=%an <%ae>%n%cn <%ce>%n%B'
  $list=(Invoke-Git $folder 'diff-tree','--root','--no-commit-id','-r','-z','--name-status','--no-renames','--ignore-submodules=none','HEAD') -split "`0"
  for ($i=0; $i+1 -lt $list.Count; $i+=2) {
    $path=$list[$i+1]
    if ($list[$i] -eq 'D') { continue }
    $upload.changes[$path]=$null
    if ($list[$i] -ne 'M') { continue }
    $parts=@([regex]::Matches((Invoke-Git $folder 'diff-tree','-p','-U0','--no-commit-id','--no-renames','--ignore-submodules=none','--no-ext-diff','--no-textconv','HEAD','--',$path),'(?m)^@@ -\S+ \+(\d+)(?:,(\d+))? @@') | ForEach-Object {
      $first=[int]$_.Groups[1].Value; $size=if ($_.Groups[2].Success) {[int]$_.Groups[2].Value} else {1}
      if ($size) { ,@($first,($first+$size-1),$false) } else { ,@($first,($first+1),$true) }   # Lines only taken out: what is left on each side now meets.
    })
    if ($parts.Count) { $upload.changes[$path]=$parts }   # No parts: Git sees no lines in it, as in a picture. All of it is new.
  }
  $upload
}
function Test-New($item,$changes) {
  if (!$changes.ContainsKey($item.outer)) { return $false }
  $parts=$changes[$item.outer]
  if ($null -eq $parts -or $item.inside) { return $true }
  if ($item.line -isnot [int]) { return $item.line -ne 'file name' }
  foreach ($part in $parts) {
    if ($part[2]) { if ($item.line -le $part[0] -and $item.last -ge $part[1]) { return $true } }   # A detail that spans the place where lines were taken out.
    elseif ($item.line -le $part[1] -and $item.last -ge $part[0]) { return $true }
  }
  $false
}

# Writes the list, and sets $script:ending.
function Show-Check([string]$folder,$pc) {
  $script:ending=2
  $upload=Read-Upload $folder
  if ($upload.problem) { "COULD NOT CHECK: $($upload.problem). Do not upload."; return }
  $changes=$upload.changes
  $result=Search-Commit $folder @(New-PrivateRules $pc.people $pc.computers $pc.networks $pc.ids $pc.folders) $upload
  if ($upload.endings.Count) { "COULD NOT CHECK: $unlike. Do not upload."; return }
  $new=@(); $old=@()
  foreach ($item in $result.found) { if (Test-New $item $changes) { $new+=$item } else { $old+=$item } }
  $open=@(@($pc.missing)+@(Get-NameNotes $pc.people) | ForEach-Object { [pscustomobject]@{file='';why=$_} })+@($result.notChecked | Where-Object { $changes.ContainsKey($_.outer) } | Sort-Object file,why)
  $oldOpen=@($result.notChecked | Where-Object { !$changes.ContainsKey($_.outer) })
  $count=$new.Count+$open.Count; $n=0
  "PRIVACY CHECK of commit $($upload.commit)"
  if ($upload.before) { "Compared with the commit before it, $($upload.before), which GitHub shows on its branches at $($upload.where)" } else { "There is no commit before it, so everything is new. It goes to $($upload.where)" }
  "$($changes.Count-1) files added or changed, $($result.files.Count) files in all"
  ''
  if ($count) { "TO ANSWER: $count. Do not upload until the customer has answered each one. The answers count for this commit only." }
  else { 'TO ANSWER: 0. Nothing was found in what this upload adds. That does not prove there is nothing private in it: see the last line.' }
  "Found in what this upload adds: $($new.Count)"
  $new | Sort-Object file,{"$($_.line)".PadLeft(15)},kind | ForEach-Object { $n++; "  $n. $($_.file)$(if ($_.line -is [int]) {":$($_.line)"} else {" ($($_.line))"}): $($_.kind)$(if ($_.count -gt 1) {", $($_.count) matches"})" }
  "Not checked: $($open.Count)"
  $open | ForEach-Object { $n++; "  $n. $(if ($_.file) {"$($_.file): "})$($_.why)" }
  ''
  "ALREADY PUBLIC before this upload, counted per file: $($old.Count) found, $($oldOpen.Count) not checked"
  $old+$oldOpen | Group-Object outer | ForEach-Object { $skipped=@($_.Group | Where-Object { $_.why }).Count; "  $(Hide-Path $_.Name): $($_.Count-$skipped) found, $skipped not checked" }
  ''
  'NEVER LOOKED FOR, in any file: names that are not on the list, misspelled names, home addresses, phone numbers, customer words, real numbers or titles in a mockup, data copied into a text or .json file, task IDs written in other ways, words in base64 outside email parts or in other codes, what a picture shows beyond the text Windows can read, and older versions in the Git history'
  'TRUSTS: the git program on this PC. A changed git program on this PC could show the check other files'
  $script:ending=[int]($count -gt 0)
}

if ($MyInvocation.InvocationName -ne '.') {   # tests\test-privacy-check.ps1 reads this file for its functions.
  try {
    if ($Folder) { $Folder=(Resolve-Path -LiteralPath $Folder).ProviderPath }
    Show-Check $Folder (Read-ThisPC $Names $Snapshot)
    exit $ending
  } catch { "COULD NOT CHECK: $($_.Exception.GetType().Name) at line $($_.InvocationInfo.ScriptLineNumber). Do not upload."; exit 2 }   # The message itself can hold a private path.
}

# R43: checks that the private details planted in a prepared upload are found, and that the check never passes over what it could not do.
# Every name, address and key here is made up. They are put together from pieces, so this file does not set off the check itself.
# powershell -NoProfile -ExecutionPolicy Bypass -File tests/test-privacy-check.ps1
param([string]$Out = $env:TEMP, [string]$App = (Split-Path $PSScriptRoot))
$ErrorActionPreference='Stop'
. (Join-Path $App 'privacy-check.ps1')
Add-Type -AssemblyName System.Drawing
$Out=Join-Path $Out "agenthub-privacy-test-$PID"
New-Item -ItemType Directory -Force $Out | Out-Null
$failed=0; $passed=0
function Check([string]$what,[bool]$ok) { if ($ok) {$script:passed++} else {$script:failed++; "FAIL $what"} }

# ---------- Made-up private details ----------
$e=[string][char]0xe9; $at='@'; $b='\'; $dash='-'; $slash='/'; $percent='%'
$list=@('# One name a line','Fakey Madeupson',"Zo$e Pretendly",'Bo Zq','Zim Nonesuch','Zed-Zam Notreal',"Qat O'Quillfeather",'Qorvo "Qor" Madeupski')
$user='C:'+$b+'Users'+$b+'madeupuser'; $mail="madeup.owner+x${at}madeup-mail.madeup"; $address='192.168'+'.4.31'; $card='02:00:00'+':00:00:01'; $otherPc='DESKTOP-'+'MADEUP1'
$keyText='sk-'+'ant-api03-MADEUPmadeup00'; $pass='pass'+'word'; $task='r77-madeup-menu'; $session='01a2b3c4-aaaa-7bbb-8ccc-0123456789ab'
$idea='20261203-'+'madeup-card'; $agent='agent-a'+'0123456789abcdef'; $keyStart='-----BEGIN RSA PRI'+'VATE KEY-----'; $keyEnd='-----END RSA PRI'+'VATE KEY-----'
$pc=@{people=@($list | Select-Object -Skip 1 | Where-Object { $_ -ne 'Bo Zq' })+'madeupuser';computers=@('MADEUP-PC7');networks=@('Madeup Attic 5G');ids=@($task,$session,'task','r8-fake');folders=@('Madeup_School');missing=@()}

$pcShort=$pc.Clone(); $pcShort.people=@($pc.people)+'Bo Zq'   # Both parts of Bo Zq are too short, so it is always an item to answer.

# ---------- Made-up uploads ----------
$github='https://github.com/madeup-owner/madeup-repo.git'   # Only written into made-up clones. Nothing is fetched.
# Stands in for GitHub: the commits New-Public made count as on GitHub's branches. The real check asks GitHub itself.
$onGitHub=[Collections.Generic.List[string]]::new(); $offline=$false; $realTips=${function:Get-GitHubTips}
function Get-GitHubTips([string]$address) { if ($script:offline) { throw 'offline' }; $script:onGitHub }
function Use-Repo([string]$repo,[string[]]$words) {
  $ErrorActionPreference='Continue'
  git -C $repo -c core.autocrlf=false -c core.safecrlf=false -c commit.gpgsign=false -c user.name=Tester -c user.email=tester@localhost @words 2>$null
  if ($LASTEXITCODE) { throw "git $words" }
}
function Put([string]$path,$content) {
  [void](New-Item -ItemType Directory -Force (Split-Path $path))
  if ($content -is [array]) { [IO.File]::WriteAllBytes($path,[byte[]]$content) } else { [IO.File]::WriteAllText($path,$content) }
}
function Save([string]$repo,[string]$message='Made up') { Use-Repo $repo 'add','-A'; Use-Repo $repo 'commit','--quiet','--allow-empty','-m',$message }
# GitHub shows only this one tip while the commands run. Else the stand-in holds the tips of every made-up repository, which no one clone has.
function Use-Tips([string]$tip,[scriptblock]$do) { $keep=$script:onGitHub; $script:onGitHub=[Collections.Generic.List[string]]::new(); $script:onGitHub.Add($tip.Trim()); try { . $do } finally { $script:onGitHub=$keep } }
# A folder whose last commit counts as the one on GitHub.
function New-Public([string]$name,$files=@{'a.txt'='fine'}) {
  $repo=Join-Path $Out $name; [void](New-Item -ItemType Directory $repo); Use-Repo $repo 'init','--quiet'
  foreach ($file in $files.Keys) { Put "$repo\$file" $files[$file] }
  Save $repo; Use-Repo $repo 'remote','add','origin',$github; Use-Repo $repo 'update-ref','refs/remotes/origin/main','HEAD'; $script:onGitHub.Add((Use-Repo $repo 'rev-parse','HEAD')); $repo
}
function Look([string]$repo,$with=$pc) { $script:said=@(Show-Check $repo $with); $script:all=$said -join "`n" }
function Says([string]$line) { [bool]@($said | Where-Object { ($_ -replace '^  \d+\. ','') -like ($line -replace '([\[\]])','`$1') }) }
function New-Zip([Collections.IDictionary]$files) {
  $memory=[IO.MemoryStream]::new(); $zip=[IO.Compression.ZipArchive]::new($memory,'Create',$true)
  foreach ($name in $files.Keys) { $s=$zip.CreateEntry($name).Open(); $bytes=$(if ($files[$name] -is [array]) {[byte[]]$files[$name]} else {[Text.Encoding]::UTF8.GetBytes($files[$name])}); if ($bytes) { $s.Write($bytes,0,$bytes.Length) }; $s.Dispose() }
  $zip.Dispose(); ,$memory.ToArray()
}
function New-Picture([string]$words) {
  $picture=[Drawing.Bitmap]::new(700,120); $g=[Drawing.Graphics]::FromImage($picture); $g.Clear([Drawing.Color]::FromArgb(20,26,38)); $g.TextRenderingHint='AntiAliasGridFit'
  $g.DrawString($words,[Drawing.Font]::new('Segoe UI',18,[Drawing.FontStyle]::Regular,[Drawing.GraphicsUnit]::Pixel),[Drawing.Brushes]::White,20,40)
  $m=[IO.MemoryStream]::new(); $picture.Save($m,[Drawing.Imaging.ImageFormat]::Png); $g.Dispose(); $picture.Dispose(); ,$m.ToArray()
}

# ---------- The agreed test: every planted item is found, and nothing else ----------
$repo=New-Public 'planted'
$want=[Collections.Generic.List[string]]::new()
function Plant([string]$path,$content,[string[]]$expect) { Put "$repo\$path" $content; $expect | ForEach-Object { $want.Add($_) } }
Plant 'names.md' "# Shots`r`nBy Fakey Madeupson.`r`nordinary line`r`nmadeupson hit it`r`nvar FakeyShots = 1;`r`nC/fakeymadeupson`r`nMADEUPSON'S CLUB`r`nthen Zim Nonesuch`r`nzed zam`r`nQat O$([char]0x2019)Madeup" @(2,4,5,6,7,8,9,10 | ForEach-Object { "names.md:${_}: person name*" })
Plant 'account.txt' 'built by madeupuser' 'account.txt:1: person name'
Plant 'accents.json' "{`n`"a`": `"Zo\u00e9`",`n`"b`": `"Zo&eacute;`",`n`"c`": `"Zo$e`",`n`"d`": `"Zoe$([char]0x301)`",`n`"e`": `"zoe`",`n`"f`": `"Zo%C3%A9`"}" @(2..7 | ForEach-Object { "accents.json:${_}: person name" })
Plant 'mail.py' "a = 1`nowner = '$mail'`n" 'mail.py:2: email address'
Plant 'folders.txt' "$user${b}x`n$($user -replace '\\','\\')${b}${b}x`n$($user -replace '\\','/')/x`n/c$($user.Substring(2) -replace '\\','/')`nC--Users${dash}madeupuser`nC%3A%5CUsers${percent}5Cmadeupuser`n/home${slash}madeupuser/x`nS-1-5-21${dash}1111-2222`nG:${b}Madeup_School${b}Course 1" @(@(1..8 | ForEach-Object { "folders.txt:${_}: user folder" })+@(1..7 | ForEach-Object { "folders.txt:${_}: person name" })+'folders.txt:9: private folder')
Plant 'network.cfg' "host=madeup-pc7`nssid=Madeup Attic 5G`nip=$address`nmac=$card`nold=$otherPc" 'network.cfg:1: computer name','network.cfg:2: network name','network.cfg:3: network address','network.cfg:4: network address','network.cfg:5: computer name'
Plant 'keys.md' "one`nkey $keyText`n${pass}: correct horse`n{`"$pass`": `"MADEUPmadeup`"}`n$keyStart`nMADE/up`n$keyEnd" @(2..5 | ForEach-Object { "keys.md:${_}: key or password*" })
Plant 'ids.js' "let a='$task';`nlet b='$idea';`nlet c='$session';`nlet d='$agent';" @(1..4 | ForEach-Object { "ids.js:${_}: task ID" })
# In JSON, \n can touch the private detail.
Plant 'log.json' "{`"a`":`"x\n$($user -replace '\\','\\')`",`n`"b`":`"x\nMADEUP-PC7`",`n`"c`":`"x\nG:\\Madeup_School`",`n`"d`":`"x\n$session`",`n`"e`":`"x\nmadeupson`",`n`"f`":`"x\nMadeup Attic 5G`"}" 'log.json:1: user folder','log.json:1: person name','log.json:2: computer name','log.json:3: private folder','log.json:4: task ID','log.json:5: person name','log.json:6: network name'
Plant 'data/scores.csv' "club,distance`n7i,150" 'data/scores.csv (whole file): data file'
Plant 'data/run.local.txt' 'x' 'data/run.local.txt (whole file): data file'
Plant 'data/server.pem' 'x' 'data/server.pem (whole file): key or password'
Plant 'windows-text.txt' ([byte[]](0xff,0xfe)+[Text.Encoding]::Unicode.GetBytes("one`r`nFakey")) 'windows-text.txt:2: person name'
Plant 'old-text.txt' ([Text.Encoding]::GetEncoding(1252).GetBytes("one`nZo$e")) 'old-text.txt:2: person name','old-text.txt: read as old Windows text*'
# Two files that look the same once their names are hidden are two items.
Plant 'Fakey swing.txt' 'nothing' '[person name] swing.txt (file name): person name'
Plant 'Madeupson swing.txt' 'nothing' '[person name] swing.txt (file name): person name'
Plant "Zo$e/report.txt" 'nothing' '[person name]/report.txt (file name): person name'
Plant 'long-line.js' (('x=1;'*300000)+" 'Fakey'") 'long-line.js:1: person name'
Plant 'bundle.zip' (New-Zip ([ordered]@{'ok.txt'="a`nzim nonesuch";'Fakey.txt'='x';'inner.zip'=(New-Zip @{'deep.txt'="a`nb`nFakey"})})) 'bundle.zip!ok.txt:2: person name','bundle.zip![person name].txt (file name): person name','bundle.zip!inner.zip!deep.txt:3: person name'
Plant 'letter.docx' (New-Zip @{'word/document.xml'='<w:p><w:r><w:t>Madeup</w:t></w:r><w:r><w:t>son</w:t></w:r></w:p>'}) 'letter.docx!word/document.xml:1: person name'
$locked=New-Zip @{'Fakey.txt'='x'}
for ($i=0; $i -lt $locked.Length-9; $i++) { if ($locked[$i] -eq 0x50 -and $locked[$i+1] -eq 0x4b) { if ($locked[$i+2] -eq 1) {$locked[$i+8]=$locked[$i+8] -bor 1} elseif ($locked[$i+2] -eq 3) {$locked[$i+6]=$locked[$i+6] -bor 1} } }
Plant 'locked.zip' $locked 'locked.zip![person name].txt (file name): person name','locked.zip: zip locked*'
$plain=New-Picture 'Weekend menu'
Plant 'shown.png' (New-Picture 'Owner: Fakey Madeupson, 3 shots') 'shown.png (in the picture): person name*','shown.png: picture: open it*'
Plant 'hidden.png' ($plain+[Text.Encoding]::ASCII.GetBytes('tEXtAuthor Fakey Madeupson')) 'hidden.png (inside the file): person name*','hidden.png: picture: open it*','hidden.png: picture details: data after the end*'
Plant 'plain.png' $plain 'plain.png: picture: open it*'
Plant 'drawing.svg' '<svg></svg>' 'drawing.svg: picture: open it*'
Plant 'page.html' "<img src=`"data:image/png;base64,$([Convert]::ToBase64String($plain))`">" 'page.html: a picture or file is stored inside*'
Plant 'tool.exe' ([byte[]](0x4d,0x5a,0,0,1,2)+[Text.Encoding]::ASCII.GetBytes("$user${b}tool.pdb")+[byte[]](0,0)) 'tool.exe (inside the file): user folder','tool.exe (inside the file): person name','tool.exe: not a text file*'
Save $repo "Add things`n`nfor Zo$e and Fakey"
$want.Add('(commit author and message):5: person name, 2 matches')
Look $repo
$items=@($said | Where-Object { $_ -match '^  \d+\. ' } | ForEach-Object { $_ -replace '^  \d+\. ','' }); $left=[Collections.Generic.List[string]]::new([string[]]$items)
$hits=0
foreach ($line in $want) { $hit=$left | Where-Object { $_ -like ($line -replace '([\[\]])','`$1') } | Select-Object -First 1; if ($hit) { $hits++; [void]$left.Remove($hit) } else { Check "planted, not listed: $line" $false } }
"$hits of $($want.Count) planted items found"
Check "every planted item is found: $hits of $($want.Count)" ($hits -eq $want.Count -and $want.Count -gt 60)
Check "nothing else is listed: $($left -join '; ')" (!$left.Count)
Check 'the number to answer is the number of items' ($all -match "TO ANSWER: $($items.Count)\. Do not upload" -and $said -contains "  $($items.Count). $($items[-1])" -and $ending -eq 1)
Check 'the result names the commit it is about' ($all -match "PRIVACY CHECK of commit $(Use-Repo $repo 'rev-parse','HEAD')")
$leaks=@('fakey','madeupson','zoe',"zo$e",'pretendly','nonesuch','madeup\.owner','madeupuser','horse','MADEUPmadeup',$task,'madeup-card','attic','_School',[regex]::Escape($address) | Where-Object { $all -match $_ })
Check "no private text in the result: $($leaks -join ', ')" (!$leaks)

# ---------- New, or already public ----------
$big=$keyStart+"`nAAAA`nBBBB`nCCCC`n"+$keyEnd
$repo=New-Public 'public' ([ordered]@{'notes.md'="Fakey`nx`ny";'same.md'="Fakey`nZim Nonesuch`n$mail";'key.md'=$big;'Fakey.txt'='x';'shots.csv'='1';'old.csv'='1';'same.png'=$plain;'changed.png'=$plain;'gone.md'='Fakey';'b.zip'=(New-Zip @{'a.txt'='Fakey'});'win.txt'=([byte[]](0xff,0xfe)+[Text.Encoding]::Unicode.GetBytes("Fakey`nx"))})
Put "$repo\notes.md" "added`nFakey`nx`nZim Nonesuch`ny"; Put "$repo\key.md" $big.Replace('BBBB','DDDD'); Put "$repo\Fakey.txt" 'y'; Put "$repo\shots.csv" '2'; Put "$repo\changed.png" (New-Picture 'Weekend lunch')
Put "$repo\b.zip" (New-Zip @{'a.txt'='Fakey';'b.txt'='x'}); Put "$repo\win.txt" ([byte[]](0xff,0xfe)+[Text.Encoding]::Unicode.GetBytes("Fakey`ny")); Remove-Item "$repo\gone.md"
Put "$repo\caf$e [1].md" 'Fakey'; Save $repo; Look $repo
foreach ($line in 'notes.md:4: person name','key.md:1: key or password','shots.csv (whole file): data file','changed.png: picture: open it*','b.zip!a.txt:1: person name','win.txt:1: person name','cafe [1].md:1: person name') { Check "new: $line" (Says $line) }
Check "only those are new: $($said -match '^  \d+\.' -join '; ')" ($all -match 'TO ANSWER: 7\.')
Check 'a name that only moved down is already public' (Says '  notes.md: 1 found, 0 not checked')
Check 'already public is a count for each file' ((Says '  same.md: 3 found, 0 not checked') -and (Says '  ?person name?.txt: 1 found, 0 not checked') -and (Says '  old.csv: 1 found, 0 not checked') -and (Says '  same.png: 0 found, 1 not checked') -and $all -match 'counted per file: 6 found, 1 not checked')
Use-Repo $repo 'update-ref','refs/remotes/origin/main','HEAD'; $onGitHub.Add((Use-Repo $repo 'rev-parse','HEAD')); Put "$repo\b.txt" 'fine'; Save $repo; Look $repo
Check 'the next upload does not bring them back' ($ending -eq 0 -and $all -match 'TO ANSWER: 0\. Nothing was found in what this upload adds\. That does not prove')
Check 'nothing found never reads as safe' ($all -match 'NEVER LOOKED FOR' -and $all -notmatch '(?i)\bsafe\b|\bclean\b|\bpassed\b|no private details')
$first=Join-Path $Out 'first'; [void](New-Item -ItemType Directory $first); Use-Repo $first 'init','--quiet'; Use-Repo $first 'remote','add','origin',$github; Put "$first\a.md" 'Fakey'; Save $first; Look $first
Check 'a first commit is all new' ((Says 'a.md:1: person name') -and $all -match 'no commit before it')

# ---------- Similar words that are not private ----------
$repo=New-Public 'similar'
Put "$repo\words.md" @"
ZIMMER, Zims, zimmed, fakeyness, Bozqa, Bo alone, zq, notrealistic
someone@example.com, a@b.example.org, 12+x@users.noreply.github.com, noreply@anthropic.com, icon@2x.png, @types/node, git@github.com
C:\Users\<you>\x, C:\Users\Public\x, C:\Users\%USERNAME%\x, %USERPROFILE%\x, `$env:USERPROFILE, api/users/123, home/page
The password page. Passwords are hidden. tokens: 148, token: 148. The bearer token is ordinary text. sk-12 is a task
Windows 10.0.26300.1, version 4.0.30319.42000, 127.0.0.1, 12:14:20, 2026-12-14, 00:00:00:00:00:00
R43, R43-privacy-check, r77, task, 20261214, 2026-12-14-notes, agent-abc, 6f9619ff-8b86-d011-b42d-00cf4fc964ff
madeup, MADEUP-PC, attic 5g, DESKTOP-IS-HERE, data.csv is read here, Madeup_School is a name, 'data:image/png;base64,'+code
"@
Save $repo; Look $repo
Check "similar words are not listed: $($said -match '^  \d+\.' -join '; ')" ($ending -eq 0)
$script:rules=@(New-PrivateRules | Where-Object kind -eq 'key or password'); $wrong=0
foreach ($c in ([IO.File]::ReadAllText((Join-Path $PSScriptRoot 'secret-cases.json')) | ConvertFrom-Json)) {
  $script:found=[Collections.Generic.List[object]]::new(); $script:seen=@{}; $script:outer='x'
  Search-Text 'x' 'x' $c.text ''
  if (($found.Count -gt 0) -ne ($null -ne $c.want -and $c.want -cne $c.text)) { $wrong++ }
}
Check "keys are judged as the viewer judges them: $wrong differ" (!$wrong)

# ---------- What could not be checked is said ----------
$repo=New-Public 'odd'; Put "$repo\broken.zip" "PK$([char]3)$([char]4) broken"; Put "$repo\slow.txt" (('sk-a-'*400000)+" ${pass}: madeup"); Put "$repo\link" '../elsewhere'
Use-Repo $repo 'add','-A'; Use-Repo $repo 'update-index','--cacheinfo',"120000,$(Use-Repo $repo 'hash-object','-w','link'),link"; Use-Repo $repo 'commit','--quiet','-m','Made up'; Look $repo
foreach ($item in 'broken.zip: zip that could not*',"slow.txt: key or ${pass}: the search took too long",'link: a link to another place*') { Check "not checked: $item" (Says $item) }
$odd=Join-Path $Out 'plain-folder'; Put "$odd\a.txt" 'x'

# ---------- Refused: a folder that is not exactly one prepared commit ----------
function Refuses([string]$what,[string]$why,[string]$repo) { Look $repo; Check "refused: $what [$all]" ($ending -eq 2 -and $said.Count -eq 1 -and $all -like "COULD NOT CHECK: *$why*") }
$repo=New-Public 'refused' @{'a.txt'='fine';'.gitignore'='*.tmp'}; Put "$repo\b.txt" 'fine'; Save $repo; Look $repo; Check 'accepted before anything is changed' ($ending -eq 0)
Use-Repo $repo 'config','status.showUntrackedFiles','no'
Put "$repo\extra.txt" 'x'; Refuses 'an extra file, also when Git is set not to show it' 'does not match' $repo; Remove-Item "$repo\extra.txt"
Put "$repo\x.tmp" 'x'; Refuses 'an ignored file' 'does not match' $repo; Remove-Item "$repo\x.tmp"
Use-Repo $repo 'update-index','--assume-unchanged','b.txt'; Put "$repo\b.txt" 'changed'; Refuses 'a change that Git was told to pass over' 'does not match' $repo
Use-Repo $repo 'update-index','--no-assume-unchanged','b.txt'; Refuses 'a changed file' 'does not match' $repo
Use-Repo $repo 'checkout','--quiet','--','b.txt'; Use-Repo $repo 'update-index','--skip-worktree','b.txt'; Remove-Item "$repo\b.txt"; Refuses 'a file left out of the folder' 'does not match' $repo
$repo=New-Public 'two'; Put "$repo\b.txt" 'Fakey'; Save $repo; Put "$repo\c.txt" 'fine'; Save $repo; Use-Tips (Use-Repo $repo 'rev-parse','HEAD~2') { Refuses 'two commits that are not on GitHub' 'is not on GitHub' $repo }
$repo=New-Public 'merge'; Use-Repo $repo 'checkout','--quiet','-b','side'; Put "$repo\b.txt" 'Fakey'; Save $repo; Use-Repo $repo 'checkout','--quiet','-'; Put "$repo\c.txt" 'x'; Save $repo; Use-Repo $repo 'merge','--quiet','-m','join','side'; Refuses 'a commit that joins two lines' 'joins two lines' $repo
$repo=New-Public 'deep'; Put "$repo\b.txt" 'x'; Save $repo; $ErrorActionPreference='Continue'; git clone --quiet --depth 1 "file:///$($repo -replace '\\','/')" "$Out\deep1" 2>$null; $ErrorActionPreference='Stop'; Use-Repo "$Out\deep1" 'remote','set-url','origin',$github; Refuses 'a clone without the commit before' 'not in the clone' "$Out\deep1"
Refuses 'a folder that is not a clone' 'top folder' $odd

# ---------- The command itself, with this PC's own names ----------
# A first commit, so the real command needs nothing from GitHub.
$repo=Join-Path $Out 'command'; Put "$repo\b.txt" "fine`nFakey"; Use-Repo $repo 'init','--quiet'; Use-Repo $repo 'remote','add','origin',$github; Save $repo
Put "$Out\names.txt" ($list -join "`r`n"); Put "$Out\state.js" "window.x = {`"tasks`":[{`"id`":`"$task`"}]}"
function Run([string]$repo,[string]$names="$Out\names.txt",[string]$state="$Out\state.js") {
  $script:said=@(& powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $App 'privacy-check.ps1') -Folder $repo -Names $names -Snapshot $state); $script:all=$said -join "`n"; $script:ending=$LASTEXITCODE
}
Run $repo; Check 'ends with 1 when there is something to answer' ($ending -eq 1 -and (Says 'b.txt:2: person name'))
Run "$Out\none"; Check 'ends with 2 when the folder is not there' ($ending -eq 2 -and $all -match 'COULD NOT CHECK' -and $all -notmatch 'agenthub-privacy-test')
$said=@(& powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $App 'privacy-check.ps1')); $ending=$LASTEXITCODE; $all=$said -join "`n"; Check 'ends with 2 when no folder is named' ($ending -eq 2 -and $all -match 'COULD NOT CHECK')
$realUser=$env:USERNAME; $realHome=$env:USERPROFILE
try { $env:USERNAME='fine'; Run $repo } finally { $env:USERNAME=$realUser }
Check 'finds the name of the Windows account' ((Says 'b.txt:1: person name') -and (Says 'The full name on this Windows account'))
$missing="Other people's names: the private name list is missing or empty"
Put "$Out\empty.txt" "# nobody yet`r`n"
foreach ($file in "$Out\none.txt","$Out\empty.txt") { Run $repo $file; Check "asks about names without a list: $(Split-Path $file -Leaf)" ($ending -eq 1 -and (Says $missing) -and $all -match 'TO ANSWER: [1-9]') }
Run $repo "$Out\names.txt" "$Out\none.js"; Check 'asks about task IDs without the snapshot' (Says 'Real task IDs*')
(Get-Item "$Out\state.js").LastWriteTimeUtc=[DateTime]::UtcNow.AddHours(-2); Run $repo; Check 'says when the snapshot is old' (Says 'The newest task IDs*')
Put "$Out\home\.agenthub\private-names.txt" 'Fakey Madeupson'
try { $env:USERPROFILE="$Out\home"; $said=@(& powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $App 'privacy-check.ps1') -Folder $repo) } finally { $env:USERPROFILE=$realHome }
Check 'reads the list in .agenthub in the user folder' ((Says 'b.txt:2: person name') -and !(Says $missing))
Put "$Out\old-list.txt" ([Text.Encoding]::GetEncoding(1252).GetBytes("Zo$e Pretendly`r`nAl")); $read=Read-ThisPC "$Out\old-list.txt" "$Out\state.js"
Check 'reads a list saved as old Windows text' ($read.people -contains "Zo$e Pretendly")
Check 'says when a name is too short to look for' ([bool]$(try { (Get-NameNotes $read.people) -match 'too short to look for: 1' } catch { $false }))

# ---------- The faults found by the independent check (Peirce, 2026-12-14). Each of these failed before they were fixed ----------
function Get-Crc([byte[]]$bytes) { $c=[uint32]::MaxValue; foreach ($x in $bytes) { $c=$c -bxor $x; for ($k=0; $k -lt 8; $k++) { $c=if ($c -band 1) {[uint32](($c -shr 1) -bxor 0xEDB88320)} else {[uint32]($c -shr 1)} } }; [uint32]($c -bxor [uint32]::MaxValue) }
function Get-Big([uint32]$n,[int]$size=4) { $bytes=[BitConverter]::GetBytes($n)[0..($size-1)]; [array]::Reverse($bytes); ,[byte[]]$bytes }
function Add-PngChunk([byte[]]$png,[string]$type,[byte[]]$data) {   # Put before IEND, the last 12 bytes.
  $body=[byte[]]([Text.Encoding]::ASCII.GetBytes($type)+$data)
  ,[byte[]]($png[0..($png.Length-13)]+(Get-Big $data.Length)+$body+(Get-Big (Get-Crc $body))+$png[($png.Length-12)..($png.Length-1)])
}
function Get-Ascii([string]$text) { ,[Text.Encoding]::ASCII.GetBytes($text) }
function New-Zlib([string]$text) {
  $m=[IO.MemoryStream]::new(); $d=[IO.Compression.DeflateStream]::new($m,[IO.Compression.CompressionMode]::Compress,$true); $t=Get-Ascii $text; $d.Write($t,0,$t.Length); $d.Dispose()
  $a=1; $b2=0; foreach ($x in $t) { $a=($a+$x)%65521; $b2=($b2+$a)%65521 }
  ,[byte[]]([byte[]](0x78,0x9c)+$m.ToArray()+(Get-Big ([uint32]($b2*65536+$a))))
}
function New-Jpeg([string]$artist) {   # A photo whose hidden details hold an artist and a GPS part.
  $p=[Drawing.Bitmap]::new(40,20); $m=[IO.MemoryStream]::new(); $p.Save($m,[Drawing.Imaging.ImageFormat]::Jpeg); $p.Dispose(); $jpg=$m.ToArray()
  $name=Get-Ascii "$artist`0"
  $tiff=[byte[]](0x49,0x49,0x2a,0,8,0,0,0, 2,0, 0x3b,1,2,0)+[BitConverter]::GetBytes([uint32]$name.Length)+[BitConverter]::GetBytes([uint32]56)+[byte[]](0x25,0x88,4,0,1,0,0,0,38,0,0,0, 0,0,0,0)+[byte[]](1,0, 0,0,1,0,4,0,0,0,2,2,0,0, 0,0,0,0)+$name
  $app=[byte[]](Get-Ascii "Exif`0`0")+$tiff
  ,[byte[]]($jpg[0..1]+[byte[]](0xff,0xe1)+(Get-Big ($app.Length+2) 2)+$app+$jpg[2..($jpg.Length-1)])
}
$repo=New-Public 'faults'
$expect=[Collections.Generic.List[string]]::new()
function Plant([string]$path,$content,[string[]]$items) { Put "$repo\$path" $content; $items | ForEach-Object { $expect.Add($_) } }
# 1. Codes that hide a word
Plant 'u-name.json' '{"who":"\u003cmadeupson\u003e"}' 'u-name.json:1: person name'
Plant 'u-pc.json' '{"pc":"\u0027MADEUP-PC7\u0027"}' 'u-pc.json:1: computer name'
Plant 'u-net.json' '{"ssid":"\u0027Madeup Attic 5G\u0027"}' 'u-net.json:1: network name'
Plant 'u-task.json' ('{"t":"\u0026'+$task+'\u0026"}') 'u-task.json:1: task ID'
Plant 'x-name.cpp' 'auto who = "Zo\xc3\xa9";' 'x-name.cpp:1: person name'
Plant 'brace.js' 'let who = "Zo\u{e9}";' 'brace.js:1: person name'
Plant 'letter.rtf' "{\rtf1\ansi Zo\'e9 hit it}" 'letter.rtf:1: person name'
# 2. Task IDs
Plant 'task-suffix.md' "see $task-notes/" 'task-suffix.md:1: task ID'
Plant 'task-case.md' "$($task.ToUpper()) is done" 'task-case.md:1: task ID'
Plant 'task-short.md' 'r8-fake is done' 'task-short.md:1: task ID'
# 3. Pictures stored as code
$code=[Convert]::ToBase64String($plain)
Plant 'notebook.ipynb' ('{"outputs":[{"data":{"image/'+'png":"'+$code+'"}}]}') 'notebook.ipynb: a picture or file is stored inside*'
Plant 'wrapped.html' "<img src=`"data:image/png;base64,`n  $code`">" 'wrapped.html: a picture or file is stored inside*'
Plant 'escaped.json' ('{"img":"data:image\/png;base64,'+($code -replace '/','\/')+'"}') 'escaped.json: a picture or file is stored inside*'
# 4. Hidden details of pictures, and short names in programs
Plant 'meta.png' (Add-PngChunk $plain 'tEXt' (Get-Ascii "Artist`0Madeupson")) 'meta.png (in the picture details): person name','meta.png: picture: open it*'
Plant 'packed.png' (Add-PngChunk $plain 'zTXt' ([byte[]](Get-Ascii "Comment`0`0")+(New-Zlib 'by Madeupson'))) 'packed.png (in the picture details): person name','packed.png: picture: open it*'
Plant 'odd.png' (Add-PngChunk $plain 'zzZz' (Get-Ascii 'x')) 'odd.png: picture details: *','odd.png: picture: open it*'
Plant 'photo.jpg' (New-Jpeg 'Madeupson') 'photo.jpg (in the picture details): person name','photo.jpg (in the picture details): location (GPS)','photo.jpg: picture: open it*'
$m=[IO.MemoryStream]::new(); $g=[Drawing.Bitmap]::new(8,8); $g.Save($m,[Drawing.Imaging.ImageFormat]::Gif); $g.Dispose()
Plant 'anim.gif' $m.ToArray() 'anim.gif: picture: open it*'
Plant 'tool.bin' ([byte[]](0,1,2)+(Get-Ascii 'Zam')+[byte[]](0,3)) 'tool.bin (inside the file): person name','tool.bin: not a text file*'
# 5. Content that was passed over
Plant 'utf32.txt' ([byte[]](0xff,0xfe,0,0)+[Text.Encoding]::UTF32.GetBytes("one`nby Madeupson")) 'utf32.txt:2: person name'
Plant 'half.bin' ([byte[]](0xff,0xfe)+(Get-Ascii 'by Madeupson')) 'half.bin (inside the file): person name','half.bin: *'
Plant 'surrogate.bin' ([byte[]](0xff,0xfe,0x41,0,0,0xd8,0x42,0)) 'surrogate.bin: not a text file*'
$zip=New-Zip @{'a.txt'='fine'}; $note=Get-Ascii 'packed by Madeupson'; $zip[-2]=[byte]$note.Length
Plant 'comment.zip' ([byte[]]($zip+$note)) 'comment.zip (zip comment): person name'
Plant 'folder.zip' (New-Zip @{'Madeupson/'=''}) 'folder.zip!*/ (file name): person name'
Plant 'macro.docm' (New-Zip @{'word/document.xml'='<w:p><w:r><w:t>Madeup</w:t></w:r><w:r><w:t>son</w:t></w:r></w:p>'}) 'macro.docm!word/document.xml:1: person name'
Plant 'slides.odp' (New-Zip @{'content.xml'='<text:p><text:span>Madeup</text:span><text:span>son</text:span></text:p>'}) 'slides.odp!content.xml:1: person name'
Plant 'mail.eml' ("Subject: x`r`nContent-Transfer-Encoding: base64`r`n`r`n"+[Convert]::ToBase64String((Get-Ascii "Hello`nFrom Madeupson"))) 'mail.eml!part1:2: person name'
Plant 'page.mht' "Content-Transfer-Encoding: quoted-printable`r`n`r`nFrom Madeup=`r`nson" 'page.mht!part1:1: person name'
# 6. Folder shapes
Plant 'claude.txt' ('projects/C--Users'+$dash+'kimfake-code-example/1.jsonl') 'claude.txt:1: user folder'
Plant 'dash.txt' ('C:'+$b+'Users'+$b+'kim-user'+$b+'x') 'dash.txt:1: user folder'
Plant 'unc.txt' ($b+$b+'OTHERBOX'+$b+'Users'+$b+'kimfake'+$b+'x') 'unc.txt:1: user folder'
Plant 'bash.sh' 'cd /g/Madeup_School/notes' 'bash.sh:1: private folder'
Plant 'claude-private.txt' 'projects/G--Madeup-School-notes/1.jsonl' 'claude-private.txt:1: private folder'
# 7. Parts of names
Plant 'part.md' 'Zam hit it' 'part.md:1: person name'
Plant 'nick.md' 'Qor hit it' 'nick.md:1: person name'
Plant 'caps.cs' 'int NONESUCHScore = 3;' 'caps.cs:1: person name'
# 10. Data files
Plant 'swings.dat' "club,carry`n7i,150" 'swings.dat (whole file): data file'
Plant 'dump.sql' "INSERT INTO swings VALUES (1,'7i',150);" 'dump.sql (whole file): data file'
Save $repo; Look $repo
foreach ($item in $expect) { Check "fault fixed, listed: $item" (Says $item) }
Check 'never looked for includes rows of data in a text or .json file, and other ways to write a task ID' ($all -match 'NEVER LOOKED FOR.*data copied into a text or \.json file' -and $all -match 'NEVER LOOKED FOR.*task IDs written in other ways')
$leaks=@('madeupson','kimfake','kim-user','OTHERBOX','Madeup_School','Madeup-School',$task | Where-Object { $all -match $_ })
Check "no private text in the result: $($leaks -join ', ')" (!$leaks)
# 8. G1: a clone of a local clone. It must say which address it compared with, without any sign-in part.
$stage=Join-Path $Out 'g1-stage'; Use-Repo $Out 'clone','--quiet',(New-Public 'g1'),$stage; Put "$stage\unpublished.md" 'Madeupson'; Save $stage
$clone=Join-Path $Out 'g1-clone'; Use-Repo $Out 'clone','--quiet',$stage,$clone; Put "$clone\b.md" 'fine'; Save $clone
Refuses 'a clone that was not made from GitHub' 'github.com' $clone
Use-Repo $clone 'remote','remove','origin'; Refuses 'a clone with no origin' 'github.com' $clone
$repo=New-Public 'g1-ok'; Put "$repo\b.md" 'fine'; Save $repo; Use-Repo $repo 'remote','set-url','origin',('https://madeuptoken'+$at+'github.com/madeup-owner/madeup-repo.git'); Look $repo
Check 'names the GitHub address it compared with, without the sign-in part' ($all -match 'github\.com/madeup-owner/madeup-repo' -and $all -notmatch 'madeuptoken' -and $ending -eq 0)
Use-Repo $repo 'remote','set-url','--push','origin','C:/elsewhere/repo'; Refuses 'a clone that would push somewhere else' 'github.com' $repo
# 9. G2: a change that Git's quick look misses, because size and time are put back.
$repo=New-Public 'g2'; Put "$repo\b.txt" 'ok ok ok'; $old=[DateTime]::UtcNow.AddHours(-1); (Get-Item "$repo\b.txt").LastWriteTimeUtc=$old; Save $repo
Put "$repo\b.txt" 'Madeupso'; (Get-Item "$repo\b.txt").LastWriteTimeUtc=$old; Refuses 'a changed file with its size and time put back' 'does not match' $repo
# G3: a snapshot with no task IDs, and task IDs that are never looked for.
Put "$Out\no-tasks.js" 'window.officeState = {"agents":[{"id":"someagent"}],"tasks":[]}'; $read=Read-ThisPC "$Out\names.txt" "$Out\no-tasks.js"
Check 'a snapshot without task IDs is an item' ([bool]($read.missing -match 'task IDs'))
Put "$Out\plain-ids.js" ('window.officeState = {"tasks":[{"id":"'+$task+'"},{"id":"build"}]}'); $read=Read-ThisPC "$Out\names.txt" "$Out\plain-ids.js"
Check 'task IDs that are never looked for are an item' ([bool]($read.missing -match 'never looked for.*: 1'))
# G4: a deletion that joins two parts of a name.
$repo=New-Public 'g4' @{'n.md'="Bo`nxx`nZq`n"}; Put "$repo\n.md" "Bo`nZq`n"; Save $repo; Look $repo $pcShort
Check 'a deletion that joins a name is new' (Says 'n.md:1: person name')

# ---------- The faults found by the second independent check (Peirce, 2026-12-15). Each of these failed before they were fixed ----------
# 1. Already public means on GitHub's branches as GitHub itself shows them, not as this clone remembers.
$gh=New-Public 'r1'; $stage=Join-Path $Out 'r1-stage'; Use-Repo $Out 'clone','--quiet',$gh,$stage; Put "$stage\unpublished.md" 'Madeupson'; Save $stage
function New-StageClone([string]$name) { $c=Join-Path $Out $name; Use-Repo $Out 'clone','--quiet',$stage,$c; Put "$c\b.md" 'fine'; Save $c; $c }
$c=New-StageClone 'r1-seturl'; Use-Repo $c 'remote','set-url','origin',$github; Use-Tips (Use-Repo $gh 'rev-parse','HEAD') { Refuses 'origin set to GitHub after cloning a local clone' 'not on GitHub' $c }
$c=New-StageClone 'r1-insteadof'; $u=(Use-Repo $c 'remote','get-url','origin').Trim(); Use-Repo $c 'config','url.https://github.com/madeup-owner/.insteadOf',($u.Substring(0,$u.Length-'r1-stage'.Length)); Refuses 'a local address that reads as GitHub' 'GitHub' $c
$c=Join-Path $Out 'r1-mirror'; Use-Repo $Out 'clone','--quiet',$gh,$c; Use-Repo $c 'remote','set-url','origin',$github; Use-Repo $c 'remote','add','mirror',$stage
Use-Repo $c 'config','remote.mirror.fetch','+refs/heads/*:refs/remotes/origin/*'; Use-Repo $c 'fetch','--quiet','mirror'; Use-Repo $c 'reset','--quiet','--hard',"refs/remotes/origin/$((Use-Repo $stage 'symbolic-ref','--short','HEAD').Trim())"; Put "$c\b.md" 'fine'; Save $c
Use-Tips (Use-Repo $gh 'rev-parse','HEAD') { Refuses 'another remote that writes what origin seems to have' 'not on GitHub' $c }
$repo=New-Public 'r1-offline'; Put "$repo\b.md" 'fine'; Save $repo; $offline=$true; try { Refuses 'GitHub cannot be reached' 'GitHub could not be reached' $repo } finally { $offline=$false }
# 2. Files are read from the commit: a filter can show the folder one text while the commit holds another.
$repo=New-Public 'r2'; Use-Repo $repo 'config','filter.mask.clean','sed s/Alias/Madeupson/'; Use-Repo $repo 'config','filter.mask.smudge','sed s/Madeupson/Alias/'
Put "$repo\.gitattributes" "*.md filter=mask`n"; Put "$repo\n.md" "seen by Alias`n"; Save $repo; Look $repo
Check "a filter does not hide the commit's own text [$($said[0])]" ((Use-Repo $repo 'cat-file','-p','HEAD:n.md') -match 'Madeupson' -and (Says 'n.md:1: person name'))
# 6. GitHub addresses: compared letter by letter, shown as they are set, never with two dots.
$repo=New-Public 'r6'; Put "$repo\b.md" 'fine'; Save $repo
foreach ($address in "https://g$([char]0x130)thub.com/madeup-owner/madeup-repo.git","https://g$([char]0x131)thub.com/madeup-owner/madeup-repo.git",'https://github.com/madeup-owner/..','https://github.com./madeup-owner/madeup-repo.git','file://github.com/madeup-owner/madeup-repo.git') {
  Use-Repo $repo 'remote','set-url','origin',$address; Refuses "a look-alike address: $address" 'github.com' $repo
}
Use-Repo $repo 'remote','set-url','origin','https://GITHUB.COM/madeup-owner/madeup-repo.git'; Look $repo
Check 'shows the address exactly as it is set' ($ending -eq 0 -and $all -cmatch 'at https://GITHUB\.COM/madeup-owner/madeup-repo\.git')
Use-Repo $repo 'remote','set-url','origin',$github
# 7. A name whose parts are all under 3 letters.
Look $repo $pcShort; Check 'a name with only short parts is an item' ($ending -eq 1 -and (Says '*fewer than 3 letters: 1*only*in the order*'))
# 8, 9, 10 and 3, 4, 5: planted.
function Get-Le([long]$n,[int]$size) { ,[byte[]]([BitConverter]::GetBytes([uint64]$n)[0..($size-1)]) }
function Join-Bytes { $list=[Collections.Generic.List[byte]]::new(); foreach ($part in $args) { if ($null -ne $part) { $list.AddRange([byte[]]$part) } }; ,$list.ToArray() }
function Get-Latin([string]$text) { ,[Text.Encoding]::GetEncoding(28591).GetBytes($text) }
function New-Tiff([byte[]]$words,[switch]$gps) {   # A 1x1 grey TIFF with a description, and a GPS part if asked.
  $n=if ($gps) {11} else {10}; $textAt=8+2+12*$n+4; $pixelAt=$textAt+$words.Length; $gpsAt=$pixelAt+2
  $rows=@(@(256,3,1,1),@(257,3,1,1),@(258,3,1,8),@(259,3,1,1),@(262,3,1,1),@(270,2,$words.Length,$textAt),@(273,4,1,$pixelAt),@(277,3,1,1),@(278,3,1,1),@(279,4,1,1))
  if ($gps) { $rows+=,@(34853,4,1,$gpsAt) }
  $ifd=Get-Le $n 2; foreach ($row in $rows) { $ifd=Join-Bytes $ifd (Get-Le $row[0] 2) (Get-Le $row[1] 2) (Get-Le $row[2] 4) (Get-Le $row[3] 4) }
  Join-Bytes (Get-Latin 'II') (Get-Le 42 2) (Get-Le 8 4) $ifd (Get-Le 0 4) $words ([byte[]](0x80,0)) $(if ($gps) { Join-Bytes (Get-Le 1 2) (Get-Le 1 2) (Get-Le 2 2) (Get-Le 2 4) (Get-Latin "N`0`0`0") (Get-Le 0 4) })
}
function New-Webp([byte[]]$exif) { $chunk=Join-Bytes (Get-Latin 'EXIF') (Get-Le $exif.Length 4) $exif $(if ($exif.Length % 2) { ,[byte[]]@(0) }); $vp8x=Join-Bytes (Get-Latin 'VP8X') (Get-Le 10 4) ([byte[]]::new(10)); Join-Bytes (Get-Latin 'RIFF') (Get-Le ($vp8x.Length+$chunk.Length+4) 4) (Get-Latin 'WEBP') $vp8x $chunk }
function New-Gif([string[]]$blocks) {
  $note=Join-Bytes ([byte[]](0x21,0xfe)); foreach ($block in $blocks) { $note=Join-Bytes $note ([byte[]]@($block.Length)) (Get-Latin $block) }
  Join-Bytes (Get-Latin 'GIF89a') ([byte[]](1,0,1,0,0x80,0,0,0,0,0,255,255,255)) $note ([byte[]](0,0x2c,0,0,0,0,1,0,1,0,0,2,2,0x44,1,0,0x3b))
}
function New-RawZip([byte[]]$name,[byte[]]$extra,[byte[]]$note,[switch]$zip64) {   # One stored file, made by hand.
  $data=Get-Latin 'fine'; $crc=Get-Le (Get-Crc $data) 4
  $local=Join-Bytes (Get-Le 0x04034b50 4) (Get-Le 20 2) (Get-Le 0 2) (Get-Le 0 2) (Get-Le 0 4) $crc (Get-Le 4 4) (Get-Le 4 4) (Get-Le $name.Length 2) (Get-Le $extra.Length 2) $name $extra $data
  $central=Join-Bytes (Get-Le 0x02014b50 4) (Get-Le 20 2) (Get-Le 20 2) (Get-Le 0 2) (Get-Le 0 2) (Get-Le 0 4) $crc (Get-Le 4 4) (Get-Le 4 4) (Get-Le $name.Length 2) (Get-Le $extra.Length 2) (Get-Le $note.Length 2) (Get-Le 0 8) (Get-Le 0 4) $name $extra $note
  $end=if ($zip64) { Join-Bytes (Get-Le 0x06064b50 4) (Get-Le 44 8) (Get-Le 45 2) (Get-Le 45 2) (Get-Le 0 8) (Get-Le 1 8) (Get-Le 1 8) (Get-Le $central.Length 8) (Get-Le $local.Length 8) (Get-Le 0x07064b50 4) (Get-Le 0 4) (Get-Le ($local.Length+$central.Length) 8) (Get-Le 1 4) (Get-Le 0x06054b50 4) (Get-Le 0 4) (Get-Le 0xffff 2) (Get-Le 0xffff 2) (Get-Le 4294967295 4) (Get-Le 4294967295 4) (Get-Le 0 2) }
    else { Join-Bytes (Get-Le 0x06054b50 4) (Get-Le 0 4) (Get-Le 1 2) (Get-Le 1 2) (Get-Le $central.Length 4) (Get-Le $local.Length 4) (Get-Le 0 2) }
  Join-Bytes $local $central $end
}
$repo=New-Public 'recheck'; $expect=[Collections.Generic.List[string]]::new()
Plant 'n-shy.md' "seen by Madeup$([char]0xad)son" 'n-shy.md:1: person name'
Plant 'n-shy.html' 'seen by Madeup&shy;son' 'n-shy.html:1: person name'
Plant 'n-zero.md' "seen by Madeup$([char]0x200b)son" 'n-zero.md:1: person name'
Plant 'n-tags.html' '<p>seen by <b>Madeup</b>son</p>' 'n-tags.html:1: person name'
Plant 'n-break.txt' "seen by Madeup-`nson" 'n-break.txt:1: person name'
Plant 'n-moji.md' "seen by Zo$([char]0xc3)$([char]0xa9)" 'n-moji.md:1: person name'
Plant 'n-wide.md' ('seen by '+(-join @('Madeupson'.ToCharArray() | ForEach-Object { [char]([int]$_+0xfee0) }))) 'n-wide.md:1: person name'
Plant 'i-under.md' "notes in $($task -replace '-','_').md" 'i-under.md:1: task ID'
Plant 'i-space.md' "task $($task -replace '-',' ') is done" 'i-space.md:1: task ID'
Plant 'i-under-plain.md' 'see design_review.md' 'i-under-plain.md:1: task ID'
Plant 'f-wsl.txt' ($b+$b+'wsl$'+$b+'Ubuntu'+$b+'home'+$b+'kimfake'+$b+'x') 'f-wsl.txt:1: user folder'
Plant 'f-docs.txt' ('C:'+$b+'Documents and Settings'+$b+'kimfake'+$b+'x') 'f-docs.txt:1: user folder'
Plant 'p-latin.tif' (New-Tiff (Join-Bytes (Get-Latin "by Zo$e") ([byte[]]@(0)))) 'p-latin.tif (in the picture details): person name'
Plant 'p-gps.tif' (New-Tiff (Get-Latin "x`0") -gps) 'p-gps.tif (in the picture details): location (GPS)'
Plant 'p-exif.webp' (New-Webp (New-Tiff (Join-Bytes (Get-Latin "by Zo$e") ([byte[]]@(0))))) 'p-exif.webp (in the picture details): person name'
Plant 'p-gps.webp' (New-Webp (New-Tiff (Get-Latin "x`0") -gps)) 'p-gps.webp (in the picture details): location (GPS)'
Plant 'p-split.gif' (New-Gif @('photo by Madeup','son')) 'p-split.gif (in the picture details): person name'
Plant 'z-zip64.zip' (New-RawZip (Get-Latin 'a.txt') @() (Get-Latin 'packed by Madeupson') -zip64) 'z-zip64.zip (zip comment): person name'
Plant 'z-cp437.zip' (New-RawZip (Join-Bytes (Get-Latin 'Zo') ([byte[]]@(0x82)) (Get-Latin '.txt')) @() @()) 'z-cp437.zip![person name].txt (file name): person name'
$unicodeName=[Text.Encoding]::UTF8.GetBytes('Madeupson.txt')
Plant 'z-upath.zip' (New-RawZip (Get-Latin 'a.txt') (Join-Bytes (Get-Le 0x7075 2) (Get-Le (5+$unicodeName.Length) 2) ([byte[]]@(1)) (Get-Le (Get-Crc (Get-Latin 'a.txt')) 4) $unicodeName) @()) 'z-upath.zip![person name].txt (file name): person name'
Plant 'i-prose.md' 'the design review is done' @()
$pcIds=$pc.Clone(); $pcIds.ids=@($pc.ids)+'design-review'
Save $repo; Look $repo $pcIds
foreach ($item in $expect) { Check "recheck fault fixed, listed: $item" (Says $item) }
Check 'a task ID without a digit is not found in ordinary words: design review' (!(Says 'i-prose.md*'))

# ---------- The faults found by the third independent check (Peirce, 2026-12-15). Each of these failed before they were fixed ----------
# NF1. A console whose input coding starts with a BOM, as code page 65001 does, must not stop the check.
$repo=New-Public 'nf1'; Put "$repo\b.md" 'seen by Madeupson'; Save $repo
$saved=[Console]::InputEncoding; $bom=-1
try { [Console]::InputEncoding=[Text.UTF8Encoding]::new($true); $bom=[Console]::InputEncoding.GetPreamble().Length; Look $repo } catch { $said=@("stopped: $($_.Exception.Message)"); $all=$said[0] } finally { [Console]::InputEncoding=$saved }
Check "console input with a BOM ($bom marker bytes) does not stop the check [$($said[0])]" ($bom -eq 3 -and (Says 'b.md:1: person name'))
# NF2 and NF3. Git can be told to show other objects in place of the real ones.
$repo=New-Public 'nf2'; Put "$repo\n.md" 'seen by Madeupson'; Save $repo
Put "$Out\clean.tmp" 'seen by nobody'; $clean=(Use-Repo $repo 'hash-object','-w',"$Out\clean.tmp").Trim(); $real=(Use-Repo $repo 'rev-parse','HEAD:n.md').Trim(); $head=(Use-Repo $repo 'rev-parse','HEAD').Trim()
Use-Repo $repo 'replace',$real,$clean; Refuses 'a replace ref' 'in place of' $repo; Use-Repo $repo 'replace','-d',$real
Put "$repo\.git\info\grafts" "$head`n"; Refuses 'a grafts file' 'in place of' $repo; Remove-Item "$repo\.git\info\grafts"
Look $repo; Check 'accepted again without them' ($ending -eq 1 -and (Says 'n.md:1: person name'))
# NF4. Files stored with Git LFS: the commit holds only a pointer. The rule must not fit a.txt, which is already committed as it is:
# Git would then find it changed or not, depending on the second in which it was written.
$repo=New-Public 'nf4'; Put "$repo\pointer.bin" "version https://git-lfs.github.com/spec/v1`noid sha256:$('0'*64)`nsize 12`n"
$lfs=[bool]$(try { & git lfs version 2>$null } catch { $null })
if ($lfs) { Put "$repo\.gitattributes" "golfers.txt filter=lfs diff=lfs merge=lfs -text`n"; Put "$repo\golfers.txt" 'Madeupson' }
Save $repo; Look $repo
Check 'an LFS pointer is not checked' (Says 'pointer.bin: stored with Git LFS, its contents are not read')
Check "a path that Git LFS stores is not checked (Git LFS here: $lfs)" ($lfs -and (Says 'golfers.txt: stored with Git LFS, its contents are not read'))
# NF5. Git settings in the environment must not point the check at another repository or index.
$repo=New-Public 'nf5'; Put "$repo\n.md" 'seen by Madeupson'; Save $repo; $head=(Use-Repo $repo 'rev-parse','HEAD').Trim(); $other=New-Public 'nf5-other'
$env:GIT_DIR="$other\.git"; $env:GIT_WORK_TREE=$other; $env:GIT_INDEX_FILE="$Out\no-index"; $env:GIT_CONFIG_PARAMETERS="'core.attributesfile'='$($Out -replace '\\','/')/none'"
try { Look $repo } finally { Remove-Item Env:GIT_DIR,Env:GIT_WORK_TREE,Env:GIT_INDEX_FILE,Env:GIT_CONFIG_PARAMETERS }
Check "Git settings in the environment are not used [$($said[0])]" ($all -match "commit $head" -and (Says 'n.md:1: person name'))
# NF7. A branch tip on GitHub that the clone does not have.
$repo=New-Public 'nf7'; Put "$repo\b.md" 'fine'; Save $repo; $keep=$onGitHub; $onGitHub=[Collections.Generic.List[string]]::new(); $onGitHub.Add('1234567890'*4)
try { Refuses 'GitHub has a branch tip this clone does not have' 'fetch' $repo } finally { $onGitHub=$keep }
# 6. Task IDs with a digit, with more spaces, a tab or a line break between the parts.
$repo=New-Public 'nf-ids'; $expect=[Collections.Generic.List[string]]::new()
Plant 'i-two.md' "task $($task -replace '-','  ') is done" 'i-two.md:1: task ID'
Plant 'i-tab.md' "task $($task -replace '-',"`t") is done" 'i-tab.md:1: task ID'
Plant 'i-break.md' "task $($task.Substring(0,10) -replace '-',' ')`n$($task.Substring(11)) is done" 'i-break.md:1: task ID'
Save $repo; Look $repo
foreach ($item in $expect) { Check "third check fault fixed, listed: $item" (Says $item) }
# A real snapshot holds about 1,840 task IDs. With spaces and line breaks allowed between their parts, the rule must still be ready within its time limit.
# Made-up IDs of three made-up words and a number, so they share few beginnings, as real ones do. The seed only fixes the made-up words.
$random=[Random]::new(43); $word={ -join (1..6 | ForEach-Object { [char](97+$random.Next(26)) }) }
$many=@(0..1999 | ForEach-Object { "$(& $word)-$(& $word)-$(& $word)-$_" }); $pcMany=$pc.Clone(); $pcMany.ids=@($pc.ids)+$many
$repo=New-Public 'many-ids'; Put "$repo\b.md" "see $($task -replace '-',' ') and $($many[1234] -replace '-',' ')"; Save $repo
$clock=[Diagnostics.Stopwatch]::StartNew(); try { Look $repo $pcMany } catch { $said=@("COULD NOT finish: $($_.Exception.GetBaseException().GetType().Name)"); $ending=-1 }
Check "2,000 more task IDs: the check finishes in $([int]$clock.Elapsed.TotalSeconds) s, under 60 s, and finds both [$(@($said | Where-Object { $_ -match 'b\.md|TO ANSWER|too long|COULD NOT' }) -join ' / ')]" ($ending -eq 1 -and (Says 'b.md:1: task ID, 2 matches') -and $clock.Elapsed.TotalSeconds -lt 60)
# 7 and NF6. The decision is credited rightly, and what the check trusts is said.
Check 'the space rule is credited to the Project Manager' ([IO.File]::ReadAllText((Join-Path $App 'privacy-check.ps1')) -match 'Project Manager decision, 2026-12-15' -and [IO.File]::ReadAllText((Join-Path $App 'privacy-check.ps1')) -notmatch 'customer, 2026-12-15')
Check 'the result says that it trusts the git program on this PC' ($all -match 'TRUSTS:.*git program')

# ---------- The faults found by the fourth independent check (Peirce, 2026-12-15). Each of these failed before they were fixed ----------
function Look-Safely([string]$repo) { try { Look $repo } catch { $script:said=@("stopped: $($_.Exception.Message)"); $script:all=$said[0]; $script:ending=-1 } }
# P1. Every form that git-lfs 3.7.1 reads as a pointer, tried with: git lfs pointer --check. A file that only looks like one is listed and still searched.
$repo=New-Public 'p1'; $rest="oid sha256:$('0'*64)`nsize 12`n"; $v='version https://git-lfs.github.com/spec/v1'; $ext="ext-0-madeup sha256:$('1'*64)"
$forms=[ordered]@{'hawser'="version https://hawser.github.com/spec/v1`n$rest";'media'="version http://git-media.io/v/2`n$rest";'blank-first'="`n`n$v`n$rest";'spaces-first'="  `t$v`n$rest";'nbsp-first'="$([char]0xa0)$v`n$rest";'crlf'="$v`n$rest" -replace "`n","`r`n";'ext-first'="$ext`n$v`n$rest";'ext-second'="$v`n$ext`n$rest";'late'="$("`n"*880)$v`n$rest"}
foreach ($f in $forms.Keys) { Put "$repo\$f.bin" $forms[$f] }; Put "$repo\looks-like.md" "$v`nseen by Madeupson"; Put "$repo\about-lfs.md" 'We use git-lfs and git-media here'
Save $repo; Look $repo
foreach ($f in $forms.Keys) { Check "a Git LFS pointer is not checked: $f" (Says "$f.bin: stored with Git LFS, its contents are not read") }
Check 'a text that looks like a pointer is listed and still searched' ((Says 'looks-like.md: stored with Git LFS*') -and (Says 'looks-like.md:2: person name'))
Check 'a text about Git LFS is not listed' (!(Says 'about-lfs.md*'))
# P2. Git's commit-graph file can give a commit another parent. The edited file makes an unpublished commit look public.
$repo=New-Public 'p2'; $base=(Use-Repo $repo 'rev-parse','HEAD').Trim(); $branch=(Use-Repo $repo 'symbolic-ref','--short','HEAD').Trim()
function Save-On([string]$date) { $env:GIT_AUTHOR_DATE=$date; $env:GIT_COMMITTER_DATE=$date; try { Save $repo } finally { Remove-Item Env:GIT_AUTHOR_DATE,Env:GIT_COMMITTER_DATE }; (Use-Repo $repo 'rev-parse','HEAD').Trim() }
Use-Repo $repo 'checkout','--quiet','-b','work'; Put "$repo\unpublished.md" 'seen by Madeupson'; $hidden=Save-On '2027-01-01T00:00:00Z'; Put "$repo\b.md" 'fine'; $null=Save-On '2027-01-02T00:00:00Z'
Use-Repo $repo 'checkout','--quiet',$branch; foreach ($k in 1..3) { Put "$repo\p$k.txt" 'fine'; $tip=Save-On "2028-0$k-01T00:00:00Z"; if ($k -eq 2) { $middle=$tip } }; Use-Repo $repo 'checkout','--quiet','work'
Use-Repo $repo 'commit-graph','write','--reachable'; $path="$repo\.git\objects\info\commit-graph"; (Get-Item -LiteralPath $path).IsReadOnly=$false; $b=[IO.File]::ReadAllBytes($path); $off=@{}
for ($i=0; $i -lt $b[6]; $i++) { $off[[Text.Encoding]::ASCII.GetString($b,8+12*$i,4)]=Read-Number $b (12+12*$i) 8 $true }
$ids=@(for ($k=$off['OIDL']; $k -lt $off['OIDL']+20*(Read-Number $b ($off['OIDF']+1020) 4 $true); $k+=20) { -join ($b[$k..($k+19)] | ForEach-Object { $_.ToString('x2') }) })
$b[$off['CDAT']+36*[Array]::IndexOf($ids,$middle)+23]=[byte][Array]::IndexOf($ids,$hidden)   # The first parent of $middle, as a place in the list.
[Security.Cryptography.SHA1]::Create().ComputeHash($b,0,$b.Length-20).CopyTo($b,$b.Length-20); [IO.File]::WriteAllBytes($path,$b)
$fooled=$true; try { Use-Repo $repo 'merge-base','--is-ancestor',$hidden,$tip } catch { $fooled=$false }
Use-Tips $tip { Look-Safely $repo }; Check "an edited commit-graph file does not make a commit public (it fools Git itself: $fooled) [$($said[0])]" ($fooled -and $ending -eq 2 -and $all -match "not on GitHub's branches")
# P3. Every file is read again, whatever its time says, and only in the folder that was named.
foreach ($time in '1985-01-01','1970-01-01','1969-06-01','2026-01-01') {
  $repo=New-Public "p3-$time"; $when=[DateTime]::SpecifyKind([DateTime]$time,'Utc')
  Put "$repo\b.txt" 'ok ok ok'; (Get-Item "$repo\b.txt").LastWriteTimeUtc=$when; Save $repo; Look $repo; $before=$ending
  Put "$repo\b.txt" 'Fakey ok'; (Get-Item "$repo\b.txt").LastWriteTimeUtc=$when; Refuses "a changed file of the same size and the time $time" 'does not match' $repo
  Check "the same file before the change is accepted: $time" ($before -eq 0)
}
$repo=New-Public 'p3-worktree'; Put "$repo\b.txt" 'ok'; Save $repo; $copy=Join-Path $Out 'p3-copy'; [void](New-Item -ItemType Directory $copy); Copy-Item "$repo\a.txt","$repo\b.txt" $copy
Use-Repo $repo 'config','core.worktree',($copy -replace '\\','/'); Put "$repo\b.txt" 'Fakey'; Refuses 'core.worktree set to another folder' 'core.worktree' $repo
# P4. A commit can hold more lines than Git shows.
$repo=New-Public 'p4'; Put "$repo\b.md" 'fine'; Use-Repo $repo 'add','-A'; $tree=(Use-Repo $repo 'write-tree').Trim(); $parent=(Use-Repo $repo 'rev-parse','HEAD').Trim()
function Use-Commit([string]$lines) {
  $who="Tester <tester${at}localhost> 1765000000 +0000"; Put "$Out\commit.tmp" "tree $tree`nparent $parent`nauthor $who`ncommitter $who`n$lines`nMade up`n"
  Use-Repo $repo 'update-ref','HEAD',(Use-Repo $repo 'hash-object','-t','commit','-w',"$Out\commit.tmp").Trim(); Look $repo
}
$why='(commit author and message): the commit has lines that Git does not show. Read them with: git cat-file commit HEAD'
Use-Commit "x-reviewer Fakey Madeupson`n"; Check "an extra line in the commit is listed and searched [$($said -match '^  \d')]" ((Says $why) -and (Says '(extra lines in the commit):1: person name'))
Use-Commit "x-note`n Madeupson`n"; Check 'so is the second part of an extra line' ((Says $why) -and (Says '(extra lines in the commit):2: person name'))
Use-Commit "gpgsig -----BEGIN SSH SIGNATURE-----`n $('QW5u'*15)`n -----END SSH SIGNATURE-----`n"; Check 'a signed commit is not listed' ($ending -eq 0)
# P6. The empty folder for the question to GitHub is removed after a time-out too. This stand-in takes the call and never answers.
$listener=[Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback,0); $listener.Start(); $there=@(Get-ChildItem $env:TEMP -Directory -Filter 'agenthub-github-*' | ForEach-Object Name); $keepLimit=$answerLimit; $answerLimit=3000; $why=''
try { $null=& $realTips "http://127.0.0.1:$($listener.LocalEndpoint.Port)/madeup/madeup.git" } catch { $why=$_.Exception.Message } finally { $listener.Stop(); $answerLimit=$keepLimit }
$left=@(Get-ChildItem $env:TEMP -Directory -Filter 'agenthub-github-*' | Where-Object { $_.Name -notin $there }); Check "the folder is removed after GitHub does not answer [$why, $($left.Count) left]" ($why -eq 'Git took too long.' -and !$left.Count)
if ($left) { Start-Sleep 2; $left | Remove-Item -Recurse -Force -ErrorAction SilentlyContinue }
# 7. A git program that never answers the list of files. This stand-in stops by itself after 40 seconds, so that a test of a build without a limit ends too.
$fake=Join-Path $Out 'slow-git'; [void](New-Item -ItemType Directory $fake); $real=(Get-Command git -CommandType Application)[0].Source
Add-Type -OutputAssembly "$fake\git.exe" -OutputType ConsoleApplication -TypeDefinition ('using System;using System.Diagnostics;class SlowGit{static int Main(string[] a){if(Array.IndexOf(a,"--batch")>=0){System.Threading.Thread.Sleep(40000);return 1;}string c=Environment.CommandLine;int k=c.StartsWith("\"")?c.IndexOf((char)34,1)+1:c.IndexOf((char)32);var s=new ProcessStartInfo(@"REAL",c.Substring(k).TrimStart());s.UseShellExecute=false;var p=Process.Start(s);p.WaitForExit();return p.ExitCode;}}'.Replace('REAL',$real))
$repo=New-Public 'slow'; Put "$repo\b.md" 'fine'; Save $repo; $path=$env:PATH; $answerLimit=3000; $clock=[Diagnostics.Stopwatch]::StartNew()
try { $env:PATH="$fake;$path"; Look-Safely $repo } finally { $env:PATH=$path; $answerLimit=$keepLimit }
Check "a git program that never answers stops the check after the limit [$([int]$clock.Elapsed.TotalSeconds) s, $($said[0])]" ($said[0] -eq 'stopped: Git took too long.' -and $clock.Elapsed.TotalSeconds -lt 20)
Check 'that git program is stopped too' (!@(Get-Process git -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq "$fake\git.exe" }))

# ---------- The four faults left by the fifth independent check (Peirce, 2026-12-15). Each of these failed on the accepted first version ----------
# 1. Every part of the commit that Git does not show as the author, the committer or the message. --literally: Git itself refuses to write some of these.
$repo=New-Public 'v1'; Put "$repo\b.md" 'fine'; Use-Repo $repo 'add','-A'; $tree=(Use-Repo $repo 'write-tree').Trim(); $parent=(Use-Repo $repo 'rev-parse','HEAD').Trim(); $person="<t${at}localhost> 1765000000 +0000"
function Use-RawCommit([string]$lines,[string]$message="Made up`n",[string]$author="author Tester $person") {
  Put "$Out\commit.tmp" "tree $tree`nparent $parent`n$author`ncommitter Tester $person`n$lines`n$message"
  Use-Repo $repo 'update-ref','HEAD',(Use-Repo $repo 'hash-object','-t','commit','-w','--literally',"$Out\commit.tmp").Trim(); Look $repo
}
$sign='-----BEGIN PGP SIGNATURE-----'; $hiding=[ordered]@{
  'a second tree line'=@("tree Fakey Madeupson`n");'a second author line'=@("author Fakey Madeupson $person`n");'a second committer line'=@("committer Fakey Madeupson $person`n")
  'a name alone in gpgsig'=@("gpgsig $sign`n Madeupson`n -----END PGP SIGNATURE-----`n");'the first of two author lines'=@('',"Made up`n","author Fakey Madeupson $person`nauthor Tester $person")
  'text after the author''s time'=@('',"Made up`n","author Tester $person Fakey Madeupson");'the message after a zero byte'=@('',"Made up`0by Fakey Madeupson`n");'a message that the encoding line garbles'=@("encoding IBM037`n","by Fakey Madeupson`n")}
foreach ($case in $hiding.Keys) { $a=$hiding[$case]; Use-RawCommit @a; Check "a name is found in the commit: $case [$ending]" ($ending -eq 1 -and (Says '(extra lines in the commit):*person name*')) }
foreach ($case in 'a second tree line','a second author line','a second committer line','the message after a zero byte') { $a=$hiding[$case]; Use-RawCommit @a; Check "the customer is told to read the commit: $case" (Says '(commit author and message): the commit has lines that Git does not show*') }
Use-RawCommit "encoding UTF-8`ngpgsig $sign`n `n $('QW5u'*16)`n =QW5u`n -----END PGP SIGNATURE-----`n"; Check "an ordinary signed commit with an encoding line gives no item [$ending]" ($ending -eq 0)
# 2. A new link to another repository is new, also when a .gitmodules that is public already tells Git to ignore it.
$repo=New-Public 'v2' @{'.gitmodules'="[submodule `"n`"]`n`tpath = madeupson-notes`n`turl = https://example.com/n.git`n`tignore = all`n"}
Use-Repo $repo 'clone','--quiet',$repo,"$repo\madeupson-notes"; Use-Repo $repo 'update-index','--add','--cacheinfo',"160000,$((Use-Repo $repo 'rev-parse','HEAD').Trim()),madeupson-notes"; Use-Repo $repo 'commit','--quiet','-m','Made up'; Look $repo
Check "a new link with ignore=all is new [$ending]" ((Says '[person name]-notes: a link to another repository: not checked') -and (Says '[person name]-notes (file name): person name') -and $all -match '(?m)^1 files added or changed')
# 3. The check does not start Git's file watcher, and leaves one that runs alone. Only the watchers of these two made-up folders are asked about, and stopped.
function Test-Watcher([string]$repo) { try { Use-Repo $repo 'fsmonitor--daemon','status' | Out-Null; $true } catch { $false } }
$repo=New-Public 'v3'; Put "$repo\b.md" 'fine'; Save $repo; Use-Repo $repo 'config','core.fsmonitor','true'
try { $before=Test-Watcher $repo; Look $repo; $after=Test-Watcher $repo; Check "no file watcher is left running [before $before, after $after, ending $ending]" (!$before -and !$after -and $ending -eq 0) } finally { if (Test-Watcher $repo) { Use-Repo $repo 'fsmonitor--daemon','stop' | Out-Null } }
$repo=New-Public 'v3-running'; Put "$repo\b.md" 'fine'; Save $repo; Use-Repo $repo 'config','core.fsmonitor','true'; Use-Repo $repo 'fsmonitor--daemon','start' | Out-Null
try { $before=Test-Watcher $repo; Look $repo; Check "a file watcher that ran already still runs [before $before, ending $ending]" ($before -and (Test-Watcher $repo) -and $ending -eq 0) } finally { if (Test-Watcher $repo) { Use-Repo $repo 'fsmonitor--daemon','stop' | Out-Null } }
# 4. A clean clone in which Git finds files changed for their line endings only: they have CRLF in the commit, and .gitattributes marks them as text.
function New-EndingsClone([string]$name,[string]$marks,[string]$text="one`r`ntw$([char]0xad)o`nthree`r`n") {
  $from=New-Public "$name-from" @{'a.txt'=$text;'o.md'="one`ntwo`n"}; Put "$from\.gitattributes" $marks; Use-Repo $from 'add','.gitattributes'; Use-Repo $from 'commit','--quiet','-m','Made up'
  $to=Join-Path $Out $name; Use-Repo $Out 'clone','--quiet','-c','core.autocrlf=true','-c','core.safecrlf=false',$from,$to | Out-Null; Use-Repo $to 'remote','set-url','origin',$github; $to
}
$k=0; foreach ($marks in '*.txt text','*.txt eol=crlf','*.txt text eol=lf','* text=auto') { $k++; $repo=New-EndingsClone "v4-$k" "$marks`n"; Look $repo; Check "a clean clone is accepted: $marks [$($said[0] -replace '[0-9a-f]{40}','<id>')]" ($ending -eq 0) }
$repo=New-EndingsClone 'v4-mixed' "*.txt text`n" "one`r`ntwo`nthree`n"; Look $repo; Check "a clean clone with both kinds of line endings in one file is accepted [$ending]" ($ending -eq 0)
$repo=Join-Path $Out 'v4-1'; $kept=[IO.File]::ReadAllText("$repo\a.txt")
foreach ($case in @(@('a letter',$kept.Replace('one','onX')),@('a soft hyphen taken out',$kept.Replace([string][char]0xad,'')),@('a zero byte',$kept.Replace('one',"one`0")),@('a line break at the end',"$kept`r`n"),@('one more CR',$kept.Replace("one`r","one`r`r")))) {
  [IO.File]::WriteAllText("$repo\a.txt",$case[1]); Refuses "such a clone with a real change: $($case[0])" 'does not match' $repo
}
[IO.File]::WriteAllText("$repo\a.txt",$kept); Put "$repo\o.md" "one`ntwo`nFakey`n"; Refuses 'such a clone with a change in another file' 'does not match' $repo
Use-Repo $repo 'checkout','--','o.md'; Put "$repo\extra.md" 'x'; Refuses 'such a clone with one more file' 'does not match' $repo; Remove-Item "$repo\extra.md"
Use-Repo $repo 'add','a.txt'; Refuses 'such a clone with the change staged' 'does not match' $repo
$repo=New-Public 'v4-unmarked' @{'a.txt'="one`ntwo`n"}; Put "$repo\b.md" 'x'; Save $repo; Use-Repo $repo 'config','core.autocrlf','false'; Put "$repo\a.txt" "one`r`ntwo`r`n"; Refuses 'other line endings in a file that is not marked as text' 'does not match' $repo

# ---------- The prepare and publish steps ----------
foreach ($file in '.claude\agents\github.md','.codex\agents\github.toml') {
  $path=Join-Path $App $file; if (!(Test-Path -LiteralPath $path)) { Check "$file is there" $false; continue }
  $prepare,$publish=[IO.File]::ReadAllText($path) -split '(?m)^## Publish'
  Check "$file runs the check in both steps" ($prepare -match 'privacy-check\.ps1' -and $publish -match 'Run the privacy check')
}
foreach ($file in '.claude\agents\project-manager.md','.codex\agents\project-manager.toml') {
  $text=[IO.File]::ReadAllText((Join-Path $App $file))
  Check "$file shows the numbered list and sends an answer for each item" ($text -match 'numbered privacy check list' -and $text -match 'publish\*\* request with[^\n]*answer to each numbered item')
}

Remove-Item -LiteralPath $Out -Recurse -Force
"$passed passed, $failed failed"
exit [int]($failed -gt 0)

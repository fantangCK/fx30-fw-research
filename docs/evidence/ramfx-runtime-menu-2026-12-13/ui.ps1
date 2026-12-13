param(
    [Parameter(Mandatory)][ValidatePattern('^[a-zA-Z0-9-]+$')][string]$Name,
    [ValidateSet('MENU','FN','ENTER','UP','DOWN','LEFT','RIGHT','DELETE','EXPOSURE_MODE')][string[]]$Keys,
    [ValidateRange(0,639)][int]$X,
    [ValidateRange(0,479)][int]$Y,
    [ValidateRange(1,15)][int]$Settle=1,
    [int]$Port=8765
)
$ErrorActionPreference='Stop'
$api="http://127.0.0.1:$Port/api"
$trace=Join-Path $PSScriptRoot 'ui-trace.jsonl'
function Record($obj) { $obj | ConvertTo-Json -Compress | Add-Content -LiteralPath $trace -Encoding utf8 }
function Send($route,$payload) {
    $json = ConvertTo-Json -Compress -InputObject $payload
    try {
        $r=Invoke-WebRequest "$api/$route" -Method Post -ContentType 'application/json' -Body $json -TimeoutSec 6
        Record @{name=$Name;cmd="POST $api/$route $json";status=[int]$r.StatusCode;stdout=$r.Content;stderr=''}
        if ($r.StatusCode -ne 202) {throw "Unexpected status $($r.StatusCode)"}
    } catch {
        Record @{name=$Name;cmd="POST $api/$route $json";status='failed';stderr=$_.ToString()}
        throw
    }
    Start-Sleep -Milliseconds 450
}
if ($PSBoundParameters.ContainsKey('X') -xor $PSBoundParameters.ContainsKey('Y')) {throw 'Supply X and Y together'}
$state=Invoke-RestMethod "$api/state" -TimeoutSec 6
if ($state.phase -ne 'ready') {throw "Unexpected phase $($state.phase)"}
$dest=Join-Path $PSScriptRoot "$Name.png"
if (Test-Path -LiteralPath $dest) {throw "Refusing to overwrite $dest"}
foreach($key in $Keys) {Send key @{key=$key}}
if ($PSBoundParameters.ContainsKey('X')) {
    Send touch @{phase='down';x=$X;y=$Y}
    Send touch @{phase='up';x=$X;y=$Y}
}
$null=Invoke-WebRequest "$api/snapshot.png" -TimeoutSec 6
Start-Sleep -Seconds $Settle
$r=Invoke-WebRequest "$api/snapshot.png" -OutFile $dest -PassThru -TimeoutSec 6
if ($r.StatusCode -ne 200) {throw "Snapshot HTTP $($r.StatusCode)"}
$b=[IO.File]::ReadAllBytes($dest)
$magic=[Convert]::ToHexString($b,0,8)
if ($magic -ne '89504E470D0A1A0A') {throw "Not PNG: $magic"}
$sha=(Get-FileHash -LiteralPath $dest).Hash
Record @{name=$Name;cmd="GET $api/snapshot.png";status=[int]$r.StatusCode;path=$dest;magic=$magic;bytes=$b.Length;sha256=$sha;stdout=$r.Headers.ETag -join ',';stderr=''}
"$dest bytes=$($b.Length) sha256=$sha first8=$magic"

# Local client for a normally launched GHOVLZ DAW --control on Windows.
# Example: .\GhovlzControl.ps1 track @{track='track4'; db=-6; pan=0}
[CmdletBinding()]
param(
    [Parameter(Mandatory,Position=0)]
    [ValidateSet('status','tracks','devices','params','presets','effects','meter',
                 'play','stop','seek','loop','track','add','set','preset','bypass','undo')]
    [string]$Op,
    [Parameter(Position=1)][hashtable]$Data=@{},
    [ValidateRange(1,2147483647)][int]$DawPid,
    [switch]$Raw
)
$ErrorActionPreference='Stop'
if (-not $DawPid) {
    $running=@(Get-Process -Name 'GHOVLZ DAW' -ErrorAction SilentlyContinue)
    if ($running.Count -ne 1) {
        throw 'Start GHOVLZ DAW with --control or use -DawPid to select one running instance.'
    }
    $DawPid=$running[0].Id
}
$packet=@{op=$Op.ToLowerInvariant(); id=[Guid]::NewGuid().ToString('N')}
foreach ($key in $Data.Keys) {
    if ($key -in @('id','op')) {throw 'id and op are supplied by this client.'}
    $packet[$key]=$Data[$key]
}
$encoding=[Text.UTF8Encoding]::new($false,$true)
$request=$encoding.GetBytes((ConvertTo-Json -InputObject $packet -Compress -Depth 3))
if ($request.Length -gt 4096) {throw 'Command exceeds 4096 bytes.'}

$options=[IO.Pipes.PipeOptions]::Asynchronous
if ([Enum]::IsDefined([IO.Pipes.PipeOptions],'CurrentUserOnly')) {
    $options=$options -bor [IO.Pipes.PipeOptions]::CurrentUserOnly
}
$pipe=[IO.Pipes.NamedPipeClientStream]::new(
    '.', "GHOVLZ.DAW.$DawPid.v1", [IO.Pipes.PipeDirection]::InOut, $options,
    [Security.Principal.TokenImpersonationLevel]::Anonymous)
try {
    try { $pipe.Connect(2000) }
    catch { throw "Local control unavailable for process $DawPid. Start that instance with --control." }
    $pipe.ReadMode=[IO.Pipes.PipeTransmissionMode]::Message
    $pending=$pipe.WriteAsync($request,0,$request.Length)
    if (-not $pending.Wait(2000)) {throw 'Command timed out. Check status before retrying.'}
    $buffer=[byte[]]::new(131072)
    $pending=$pipe.ReadAsync($buffer,0,$buffer.Length)
    if (-not $pending.Wait(5000)) {throw 'Reply timed out. Check status before retrying.'}
    if (-not $pipe.IsMessageComplete -or $pending.Result -eq 0) {throw 'Incomplete reply from GHOVLZ.'}
    $json=$encoding.GetString($buffer,0,$pending.Result)
    $reply=ConvertFrom-Json -InputObject $json
    if ($reply.id -cne $packet.id) {throw 'Reply ID mismatch.'}
    if ($Raw) { $json }
    elseif (-not $reply.ok) { throw "GHOVLZ $Op failed. $($reply.error)" }
    else { $reply }
} finally {
    $pipe.Dispose()
}

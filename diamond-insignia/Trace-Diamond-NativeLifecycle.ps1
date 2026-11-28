[CmdletBinding()]
param([string]$SshTarget='root@192.168.56.101',[switch]$SaveLifetime)
$ErrorActionPreference='Stop'
$ProgressPreference='SilentlyContinue'
$url='https://raw.githubusercontent.com/patmalnieksgatis-netizen/CABAL-Downloads/f6bd44d2d4c3ae0d2bae5a281fc503d823caa202/diamond-insignia/worldsvr-ingress/trace_native_session_lifecycle.py'
$expected='5b6e47239c55c6da6b28f8a43a9d42706bbceb80620202029571464d48168eb3'
$temp=Join-Path $env:TEMP ('Diamond-Trace-'+[guid]::NewGuid().ToString('N')+'.py')
$folder=Join-Path $env:USERPROFILE 'Downloads'
[void][IO.Directory]::CreateDirectory($folder)
$prefix=if($SaveLifetime){'Diamond-SaveLifetime-'}else{'Diamond-NativeLifecycle-'}
$name=$prefix+(Get-Date -Format 'yyyyMMdd-HHmmss')+'-'+[guid]::NewGuid().ToString('N').Substring(0,6)+'.txt'
$report=Join-Path $folder $name
$utf8=New-Object Text.UTF8Encoding($false)
[IO.File]::WriteAllText($report,'',$utf8)
try {
    Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile $temp -ErrorAction Stop
    if((Get-FileHash -LiteralPath $temp -Algorithm SHA256).Hash.ToLowerInvariant() -ne $expected) {
        throw 'TRACE_SOURCE_HASH_DIFFERS'
    }
    $code=[IO.File]::ReadAllText($temp)
    $remote='python3 -'
    if($SaveLifetime) {
        $remote+=' --save-lifetime'
        Write-Host 'PIRMS PARBAUDES IEEJ AR TESTA TELU CH1.'
        Write-Host 'GAIDI DIAMOND_TRACE_READY; IZEJ LIDZ TELU IZVELEI, IELOGOJIES ATPAKAL UN AIZVER KLIENTU.'
        Write-Host 'NOVEROJU LIDZ 45 SEKUNDEM VAI 40 IZSAUKUMIEM.'
    } else {
        Write-Host 'GAIDI DIAMOND_TRACE_READY; TAD IZEJ LIDZ TELU IZVELEI UN IELOGOJIES ATPAKAL.'
        Write-Host 'NOVEROJU LIDZ 45 SEKUNDEM VAI 12 IZSAUKUMIEM.'
    }
    Write-Host 'GDB PIEVIENOSANAS BRIDI CH1 VAR ISLAICIGI IEPAUZET.'
    $saved=$OutputEncoding
    $complete=$false
    try {
        $OutputEncoding=$utf8
        $code | ssh.exe -T -o ConnectTimeout=12 $SshTarget $remote | ForEach-Object {
            Write-Host $_
            [IO.File]::AppendAllText($report,([string]$_+[Environment]::NewLine),$utf8)
            if($_ -eq 'DIAMOND_LIFECYCLE_TRACE_COMPLETE') {$complete=$true}
        }
        $status=$LASTEXITCODE
    } finally {$OutputEncoding=$saved}
    if($status -ne 0 -or !$complete) {throw 'TRACE_NAV_APSTIPRINATS; ATSUTI_ATSKAITI'}
} finally {
    Remove-Item -LiteralPath $temp -Force -ErrorAction SilentlyContinue
    Write-Host "UPLOAD=$report"
}

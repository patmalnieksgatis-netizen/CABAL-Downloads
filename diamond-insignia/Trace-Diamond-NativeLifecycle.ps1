[CmdletBinding()]
param([string]$SshTarget='root@192.168.56.101',[switch]$SaveLifetime)
$ErrorActionPreference='Stop'
$ProgressPreference='SilentlyContinue'
$url='https://raw.githubusercontent.com/patmalnieksgatis-netizen/CABAL-Downloads/0dbac73e2efa5e0ebb43f529acef998c2251de6e/diamond-insignia/worldsvr-ingress/trace_native_session_lifecycle.py'
$expected='b632c9b1f2e07b091e5dd3f8b514728d89b4b279d8b0a5c432139ed5f020019f'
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

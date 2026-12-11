[CmdletBinding()]
param([string]$Port='COM10', [switch]$Antenna, [switch]$Tuning, [ValidateRange(0,10)][int]$InterruptedRetries=0, [Parameter(Mandatory=$true)][string]$OutputFile)
$ErrorActionPreference='Stop'
if($Tuning){$Antenna=$true}
# Commands time acquisition on the device; serial transfer comes afterwards.
$portHandle=[IO.Ports.SerialPort]::new($Port,115200,'None',8,'One')
$portHandle.DtrEnable=$true
$portHandle.ReadTimeout=60000
function Read-Command([string]$command) {
    $portHandle.DiscardInBuffer()
    $portHandle.Write("$command`r")
    return ($portHandle.ReadTo('ch>') -split '\r?\n' | ForEach-Object {$_.Trim()} |
        Where-Object {$_ -and $_ -ne $command})
}
function Measure-Pass([string]$waits) {
    for($attempt=0; ; $attempt++){
        $result=@(Read-Command "settletest $waits")
        if($result -notcontains 'interrupted by front-panel input'){break}
        if($attempt -ge $InterruptedRetries){throw 'Front-panel input interrupted this pass.'}
        Write-Warning "Discarding interrupted pass ($waits), retry $($attempt+1)."
        Start-Sleep -Seconds 1
    }
    if($result[0] -notmatch '^points=(\d+) ms=(\d+) tune=(\d+) mux=(\d+) dsp=(\d+)$'){
        throw "Unexpected response to settletest: $($result[0])"
    }
    $n=[int]$Matches[1]
    $elapsed=[int]$Matches[2]
    $tune=[int]$Matches[3]
    $mux=[int]$Matches[4]
    $dsp=[int]$Matches[5]
    $first=1
    $lock=$null
    if($Tuning){
        if($result[1] -notmatch '^lock checks=(\d+) timeouts=(\d+) max_ms=(\d+)$'){throw 'Missing PLL status'}
        $lock=@{checks=[int]$Matches[1];timeouts=[int]$Matches[2];max_ms=[int]$Matches[3]}
        $first=2
    }
    $samples=@(foreach($line in $result[$first..($result.Count-1)]){
        $v=$line -split '\s+'
        if($Antenna){
            if($v.Count -ne 3){throw "Incomplete antenna sample"}
            [pscustomobject]@{Hz=[int64]$v[0]; R=[double]$v[1]; I=[double]$v[2]}
            continue
        }
        if($v.Count -ne 5){throw "Incomplete RF sample"}
        [pscustomobject]@{Hz=[int64]$v[0]; R=[double]$v[1]; I=[double]$v[2]; T=[double]$v[3]; Q=[double]$v[4]}
    })
    $expected=if($Antenna){$n}else{[Math]::Min(17,$n)}
    if($samples.Count -ne $expected){throw 'Incomplete frequency set'}
    [pscustomobject]@{waits=$waits;points=$n;ms=$elapsed;tune_ms=$tune;mux_ms=$mux;dsp_ms=$dsp;lock=$lock;samples=$samples}
}
function Difference($first,$second,[string]$real,[string]$imag) {
    $dist=@($(for($j=0;$j -lt $first.samples.Count;$j++){
        $a=$first.samples[$j];$b=$second.samples[$j]
        if($a.Hz -ne $b.Hz){throw 'Sweep range changed during settling test'}
        $dr=$a.$real-$b.$real;$di=$a.$imag-$b.$imag
        [Math]::Sqrt($dr*$dr+$di*$di)
    }) | Sort-Object)
    return $dist[[int][Math]::Ceiling(0.95*$dist.Count)-1]
}
try{
    $portHandle.Open()
    Start-Sleep -Milliseconds 300
    $version=Read-Command 'version'
    if($version -notmatch '^0\.2\.0-base(?:10(?:\.[1-9])?|11(?:\.[123456789])?|13|12(?:\.(?:[1-9]|1[0-9]|2[0-9]|3[0-8]))?)$'){throw "Expected timing-capable firmware on $Port, got $version"}
    $range=Read-Command 'sweep'
    $results=@()
    if($Antenna -and $version -notmatch '^0\.2\.0-base(?:11(?:\.[1-9])?|13|12(?:\.(?:[1-9]|1[0-9]|2[0-9]|3[0-8]))?)$'){throw 'Antenna timing requires base11'}
    $default=if($Antenna){'4 0'}else{'4 5'}
    $candidates=if($Antenna){'4 0','3 0','2 0','1 0'}else{'4 5','3 4','2 3','2 2','1 1'}
    if($Tuning){
        if($version -notmatch '^0\.2\.0-(?:base11\.[23456789]|base12(?:\.(?:[1-9]|1[0-9]|2[0-9]|3[0-8]))?)$'){throw 'Tuning profiles require base11.2 through base12'}
        if(($range -join ' ').Trim() -ne '50000 1000000000 501'){throw "Configure 501 points from 50 kHz to 1 GHz before tuning tests: $range"}
        $default='4 0 1 40 40'
        $candidates='4 0 0 40 40','4 0 1 10 40','4 0 1 41 40','4 0 1 40 10','4 0 1 41 10','4 0 1 0 0'
    }
    $before=Measure-Pass $default
    foreach($candidate in $candidates){
        $trial=Measure-Pass $candidate
        $after=Measure-Pass $default
        $report=[pscustomobject]@{
            candidate=$candidate; before=$before; trial=$trial; after=$after
            s11_repeat_p95=(Difference $before $after R I); s11_trial_p95=(Difference $before $trial R I)

        }
        if(!$Antenna){
            $report | Add-Member -NotePropertyName s21_repeat_p95 -NotePropertyValue (Difference $before $after T Q)
            $report | Add-Member -NotePropertyName s21_trial_p95 -NotePropertyValue (Difference $before $trial T Q)
        }
        $before=$after
        $results+=$report
        [pscustomobject]@{version=$version;range=$range;passes=$results} |
            ConvertTo-Json -Depth 7 | Set-Content -LiteralPath $OutputFile
        $report | Select-Object candidate,@{n='ms';e={$_.trial.ms}},s11_repeat_p95,s11_trial_p95,s21_repeat_p95,s21_trial_p95
    }
}finally{$portHandle.Dispose()}


param([string]$Label="port2-initial")
$ErrorActionPreference="Stop"
$port=[System.IO.Ports.SerialPort]::new('COM3',115200)
$port.ReadTimeout=5000
function Send-Bytes([byte[]]$packet) { $port.Write($packet,0,$packet.Length) }
function Read-Bytes([int]$count) {
 $bytes=[byte[]]::new($count)
 for ($n=0;$n -lt $count;) { $n += $port.Read($bytes,$n,$count-$n) }
 return ,$bytes
}
try {
 $port.Open()
 $port.DiscardInBuffer()
 Send-Bytes ([byte[]](0,0,0,0,0,0,0,0,13))
 if ($port.ReadByte() -ne 50) { throw "V2 identification failed" }
 $startHz=[int64]914950000
 $stepHz=[int64]2000
 $points=51
 Send-Bytes ([byte[]](@(35,0)+[BitConverter]::GetBytes($startHz)))
 Send-Bytes ([byte[]](@(35,16)+[BitConverter]::GetBytes($stepHz)))
 Send-Bytes ([byte[]](@(33,32)+[BitConverter]::GetBytes([uint16]$points)))
 Send-Bytes ([byte[]](33,34,1,0))
 Start-Sleep -Milliseconds 300
 Send-Bytes ([byte[]](32,48,0))
 $rows=foreach ($batch in 1..8) {
  Send-Bytes ([byte[]](24,48,51))
  $data=Read-Bytes (32*$points)
  for ($j=0;$j -lt $points;$j++) {
   $o=$j*32
   $idx=[BitConverter]::ToUInt16($data,$o+24)
   if ($idx -ge $points) {throw "VNA FIFO index out of range: $idx"}
   $fwdRe=[BitConverter]::ToInt32($data,$o);$fwdIm=[BitConverter]::ToInt32($data,$o+4)
   $rxRe=[BitConverter]::ToInt32($data,$o+16);$rxIm=[BitConverter]::ToInt32($data,$o+20)
   $fwdP=[double]$fwdRe*$fwdRe+[double]$fwdIm*$fwdIm
   $rxP=[double]$rxRe*$rxRe+[double]$rxIm*$rxIm
   [pscustomobject]@{batch=$batch;hz=$startHz+$idx*$stepHz;fwd_re=$fwdRe;fwd_im=$fwdIm;ch1_re=$rxRe;ch1_im=$rxIm;relative_db=if ($fwdP -gt 0 -and $rxP -gt 0) {10*[Math]::Log10($rxP/$fwdP)} else {$null}}
  }
 }
 $dest=Join-Path $PSScriptRoot ("{0}-{1}.csv" -f $Label,(Get-Date -Format 'yyyyMMdd-HHmmss'))
 $rows | Export-Csv -NoTypeInformation $dest
 "Saved $($rows.Count) samples at $dest"
} finally {$port.Dispose()}

# Reads the text in a picture with Windows' own reader, on this PC only. Nothing is sent anywhere. privacy-check.ps1 uses it.
Add-Type -AssemblyName System.Runtime.WindowsRuntime
[void][Windows.Storage.StorageFile,Windows.Storage,ContentType=WindowsRuntime]
[void][Windows.Media.Ocr.OcrEngine,Windows.Foundation,ContentType=WindowsRuntime]
[void][Windows.Graphics.Imaging.BitmapDecoder,Windows.Graphics,ContentType=WindowsRuntime]
$asTask=[WindowsRuntimeSystemExtensions].GetMethods() | Where-Object { $_.Name -eq 'AsTask' -and $_.GetParameters().Count -eq 1 -and $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncOperation`1' } | Select-Object -First 1
function Wait-For($operation,[type]$type) {
  $task=$asTask.MakeGenericMethod($type).Invoke($null,@($operation))
  if (!$task.Wait(30000)) { throw 'Reading the picture took too long.' }
  $task.Result
}
function Read-Picture([string]$path) {
  $engine=[Windows.Media.Ocr.OcrEngine]::TryCreateFromUserProfileLanguages()
  if (!$engine) { throw 'Windows has no text reader for its language.' }
  $file=Wait-For ([Windows.Storage.StorageFile]::GetFileFromPathAsync($path)) ([Windows.Storage.StorageFile])
  $stream=Wait-For ($file.OpenAsync([Windows.Storage.FileAccessMode]::Read)) ([Windows.Storage.Streams.IRandomAccessStream])
  try {
    $decoder=Wait-For ([Windows.Graphics.Imaging.BitmapDecoder]::CreateAsync($stream)) ([Windows.Graphics.Imaging.BitmapDecoder])
    $picture=Wait-For ($decoder.GetSoftwareBitmapAsync()) ([Windows.Graphics.Imaging.SoftwareBitmap])
    @((Wait-For ($engine.RecognizeAsync($picture)) ([Windows.Media.Ocr.OcrResult])).Lines | ForEach-Object Text) -join "`n"
  } finally { ([IDisposable]$stream).Dispose() }
}

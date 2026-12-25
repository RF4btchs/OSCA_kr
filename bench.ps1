# 5 независимых запусков бенчмарка подряд (около минуты).
# Параллельно запускать нельзя: процессы мешали бы друг другу.
foreach ($i in 1..5) {
    New-Item -ItemType Directory -Force "results\run$i" | Out-Null
    $out = & .\bin\bench.exe "results\run$i"
    if ($LASTEXITCODE -ne 0) { throw "bench.exe failed" }
    [IO.File]::WriteAllLines("$PWD\results\run$i\output.txt", $out)
    "run $i done"
}

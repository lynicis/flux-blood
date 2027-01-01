$ErrorActionPreference = 'Stop'
if ((Get-OSArchitectureWidth) -ne 64) { throw 'Flux requires 64-bit Windows' }
$tag = "v$env:ChocolateyPackageVersion"
Install-ChocolateyZipPackage `
  -PackageName 'flux-blood' `
  -Url "https://github.com/lynicis/flux-blood/releases/download/$tag/flux-$tag-windows-x86_64.zip" `
  -UnzipLocation $PSScriptRoot `
  -Checksum '@SHA256@' `
  -ChecksumType 'sha256'

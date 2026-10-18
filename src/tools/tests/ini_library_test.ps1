#requires -Version 7.0
param([string]$Compiler, [string]$Runtime, [string]$LibrarySource)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$directory = Join-Path ([IO.Path]::GetTempPath()) ('axiom-ini-' + [guid]::NewGuid())
[void][IO.Directory]::CreateDirectory($directory)
$utf8 = [Text.UTF8Encoding]::new($false)
function Check-Ini([string]$InputText, [string]$Body, [string]$ExpectedOutput, [switch]$CheckOutput) {
    [IO.File]::WriteAllText((Join-Path $directory 'input.ini'), $InputText, $utf8)
    $source = Join-Path $directory 'check.ax'
    $binary = Join-Path $directory 'check.axbin'
    [IO.File]::WriteAllText($source, "from local import ini;`nimport std;`nfunc main:int(){`n$Body`n}", $utf8)
    & $Compiler $source -I $directory -o $binary
    if ($LASTEXITCODE -ne 0) { throw 'INI fixture compilation failed' }
    foreach ($mode in @('--vm', 'mixed')) {
        if ($mode -eq 'mixed') { & $Runtime $binary } else { & $Runtime $mode $binary }
        if ($LASTEXITCODE -ne 42) { throw "INI test failed in $mode mode" }
        if ($CheckOutput) {
            $actual = [IO.File]::ReadAllText((Join-Path $directory 'output.ini'), $utf8)
            if ($actual -cne $ExpectedOutput) { throw 'INI serialization mismatch' }
        }
    }
}
try {
    & $Compiler $LibrarySource --library -o (Join-Path $directory 'ini.axbin')
    if ($LASTEXITCODE -ne 0) { throw 'INI library compilation failed' }
    Push-Location $directory
    try {
        Check-Ini "`r`n  # comment`r`n`t; comment`r`n `t`r`na=42`r`nempty=`r`nexpr=a==b=`r`n中文=值`r`na=ignored`r`n spaced = keep `r`ncr=a`rb`r`nlast=no-newline" @'
value config:std::Config=std::Config("input.ini");
if config.find("a"S)!="42"S; {return 1;}
if config.find("empty"S)!=""S; {return 2;}
if config.find("expr"S)!="a==b="S; {return 3;}
if config.find("中文"S)!="值"S; {return 4;}
if config.find("last"S)!="no-newline"S; {return 5;}
if config.find(" spaced "S)!=" keep "S; {return 7;}
if config.find("cr"S)!="a\rb"S; {return 8;}
config.write("output.ini");
value copy:std::Config=std::Config("output.ini");
if copy.find("expr"S)!="a==b="S; {return 6;}
return 42;
'@ "a=42`nempty=`nexpr=a==b=`n中文=值`na=ignored`n spaced = keep `ncr=a`rb`nlast=no-newline`n" -CheckOutput
        Check-Ini "# empty`n`t`n; comment`n" @'
value config:std::Config=std::Config("input.ini");
config.write("output.ini");
try {config.find("missing"S);} catch(Error) {return 42;}
return 1;
'@ '' -CheckOutput
        foreach ($invalid in @('missing separator', '=empty-key')) {
            Check-Ini $invalid @'
try {value config:std::Config=std::Config("input.ini");} catch(Error) {return 42;}
return 1;
'@ ''
        }
        $equalsValue = ('=' * 2048) + 'end'
        Check-Ini "many=$equalsValue`n" @'
value config:std::Config=std::Config("input.ini");
value text:string=config.find("many"S);
if text.size()!=2051; {return 1;}
if text[2048]!="e"S; {return 2;}
config.write("output.ini");
return 42;
'@ "many=$equalsValue`n" -CheckOutput
        $records = [Text.StringBuilder]::new()
        for ($index = 0; $index -lt 129; ++$index) {
            [void]$records.Append("k$index=").Append('x' * 1024).Append("`n")
        }
        Check-Ini $records.ToString() @'
value config:std::Config=std::Config("input.ini");
if config.find("k128"S).size()!=1024; {return 1;}
config.write("output.ini");
return 42;
'@ $records.ToString() -CheckOutput
    } finally { Pop-Location }
    Write-Host 'INI parsing, round-trip, error and large-input tests passed'
} finally {
    Remove-Item -LiteralPath $directory -Recurse -Force
}

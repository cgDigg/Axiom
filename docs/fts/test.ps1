[CmdletBinding()]
param()

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$temporaryDirectory = Join-Path ([IO.Path]::GetTempPath()) ("axiom-fts-docs-" + [guid]::NewGuid().ToString('N'))
try {
    & (Join-Path $PSScriptRoot 'build.ps1') -OutputDirectory $temporaryDirectory
    if ($LASTEXITCODE -ne 0) {
        throw 'FTS documentation build failed'
    }

    $rstCount = (Get-ChildItem -LiteralPath (Join-Path $PSScriptRoot '..\rst') -Filter '*.rst' -File).Count
    $diagnosticData = Get-Content -Raw -Encoding UTF8 (Join-Path $PSScriptRoot '../diagnostics.json') | ConvertFrom-Json
    $diagnosticHtml = [IO.File]::ReadAllText((Join-Path $temporaryDirectory 'diagnostic-reference.html'))
    foreach ($entry in $diagnosticData.entries) {
        if (-not $diagnosticHtml.Contains($entry.id)) { throw "Missing rendered diagnostic: $($entry.id)" }
    }
    $experiments = [IO.File]::ReadAllText((Join-Path $temporaryDirectory 'source-labs.html'))
    foreach ($topic in @('C01_bad.ax','C15_fixed.ax','R06_fixed.ax','42','--aot-assembly','编译失败')) {
        if (-not $experiments.Contains($topic)) { throw "Missing experiment topic: $topic" }
    }
    $license = [IO.File]::ReadAllText((Join-Path $temporaryDirectory 'license.html'))
    foreach ($required in @('LGPLv3', 'GPLv3', 'LICENSE', 'Application', 'Combined Work',
        '4(d)(1)', '4(d)(0)', '源代码', '版权', '后续版本', 'lgpl-3.0.html', 'gpl-3.0.html')) {
        if (-not $license.Contains($required)) { throw "Missing license topic: $required" }
    }
    $licenseIndex = [IO.File]::ReadAllText((Join-Path $temporaryDirectory 'index.html'))
    if (-not $licenseIndex.Contains('href="license.html"')) { throw 'License tutorial is not linked' }
    $ftsCount = (Get-ChildItem -LiteralPath $temporaryDirectory -Filter '*.fts' -File).Count
    $htmlCount = (Get-ChildItem -LiteralPath $temporaryDirectory -Filter '*.html' -File).Count
    if ($ftsCount -ne $rstCount -or $htmlCount -ne $rstCount) {
        throw "Expected $rstCount FTS and HTML files, got $ftsCount and $htmlCount"
    }
    $batchEntries = [IO.File]::ReadAllLines((Join-Path $temporaryDirectory 'batch.txt'))
    if ($batchEntries.Count -ne $rstCount) {
        throw "Expected $rstCount batch entries, got $($batchEntries.Count)"
    }

    $classesFts = [IO.File]::ReadAllText((Join-Path $temporaryDirectory 'classes.fts'))
    $jitTutorial = [IO.File]::ReadAllText((Join-Path $temporaryDirectory 'annotations-and-jit.html'))
    $adaptiveTutorial = [IO.File]::ReadAllText((Join-Path $temporaryDirectory 'adaptive-jit.html'))
    $registerTutorial = [IO.File]::ReadAllText((Join-Path $temporaryDirectory 'register-allocation.html'))
    foreach($required in @('rbx','r15','register_locals','4096','8192')) {
        if(-not $registerTutorial.Contains($required)){throw "Register allocation tutorial is missing: $required"}
    }
    foreach($required in @('31','40%','20%','30','collect_jit','VM','64','--just-jit','后台')) {
        if(-not $adaptiveTutorial.Contains($required)){throw "Adaptive JIT tutorial is missing: $required"}
    }
    foreach($required in @('@unlike','AXDB 1','axiom-debug','AsmJit','128')) {
        if(-not $jitTutorial.Contains($required)){throw "JIT/debug tutorial is missing: $required"}
    }
    $nullTutorial = [IO.File]::ReadAllText((Join-Path $temporaryDirectory 'null.html'))
    $inlineTutorial = [IO.File]::ReadAllText((Join-Path $temporaryDirectory 'inline-and-const.html'))
    if (-not $nullTutorial.Contains('func null:public inline operator Empty()') -or
        -not $inlineTutorial.Contains('func add:public inline int(n:int)')) {
        throw 'Member inline/null tutorial is missing'
    }
    $stringHtml = [IO.File]::ReadAllText((Join-Path $temporaryDirectory 'string.html'))
    foreach ($required in @('string(-37)', 'index(index:int):str', 'cut(separator:string):List', '65536', 'AxiomStd', 'null:string')) {
        if (-not $stringHtml.Contains($required)) {
            throw "Virtual string tutorial is missing: $required"
        }
    }
    $classesHtml = [IO.File]::ReadAllText((Join-Path $temporaryDirectory 'classes.html'))
    $indexHtml = [IO.File]::ReadAllText((Join-Path $temporaryDirectory 'index.html'))
    $performanceHtml = [IO.File]::ReadAllText((Join-Path $temporaryDirectory 'performance.html'))
    $aotHtml = [IO.File]::ReadAllText((Join-Path $temporaryDirectory 'bytecode-and-aot.html'))
    $fhandleHtml = [IO.File]::ReadAllText((Join-Path $temporaryDirectory 'functions.html'))
    if (-not $fhandleHtml.Contains('fhandle') -or
        -not $fhandleHtml.Contains('callback.call(20)') -or
        -not $fhandleHtml.Contains('call r11') -or
        -not $fhandleHtml.Contains('AXBIN 1.4')) {
        throw 'Function handle tutorial or native indirect call description is missing'
    }
    $logicalHtml = [IO.File]::ReadAllText((Join-Path $temporaryDirectory 'operator-overloading.html'))
    if (-not $logicalHtml.Contains('4096') -or -not $logicalHtml.Contains('LSHL/LSHR') -or
        -not $logicalHtml.Contains('shift_aot_execution') -or -not $logicalHtml.Contains('warning: shift count 65') -or
        -not $logicalHtml.Contains('AXBIN 1.7')) {
        throw 'Shift width, warning or native backend documentation is missing'
    }
    if (-not $logicalHtml.Contains('LBITNOT') -or -not $logicalHtml.Contains('func !:operator int(value:int)') -or
        -not $logicalHtml.Contains('bitnot_aot_execution') -or -not $logicalHtml.Contains('AXBIN 1.6')) {
        throw 'Unary bitwise not documentation or native tests are missing'
    }
    if (-not $logicalHtml.Contains('1 | 2 &amp; 4') -or
        -not $logicalHtml.Contains('true or false and false') -or
        -not $logicalHtml.Contains('LBITAND') -or
        -not $logicalHtml.Contains('bitwise_aot_execution') -or
        -not $logicalHtml.Contains('AXBIN 1.5')) {
        throw 'Bitwise precedence or VM/native instruction documentation is missing'
    }
    if (-not $logicalHtml.Contains('func not:public operator bool(self)') -or
        -not $logicalHtml.Contains('func and:public operator bool(self, right:int)') -or
        -not $logicalHtml.Contains('logical_operator_aot_execution')) {
        throw 'Logical operator overload syntax, semantics or native tests are missing'
    }
    $practicalHtml = [IO.File]::ReadAllText((Join-Path $temporaryDirectory 'practical-standard-library.html'))
    $osHtml = [IO.File]::ReadAllText((Join-Path $temporaryDirectory 'os-library.html'))
    $standardHtml = [IO.File]::ReadAllText((Join-Path $temporaryDirectory 'standard-library.html'))
    if (-not $standardHtml.Contains('string(37)') -or -not $standardHtml.Contains('text.init(42)') -or -not $standardHtml.Contains('string_integer_aot_execution')) {
        throw 'Integer string constructor tutorial or tests are missing'
    }
    if (-not $standardHtml.Contains('ioput::byte_int') -or -not $standardHtml.Contains('ioput::int_byte') -or -not $standardHtml.Contains('ioput_byte_aot_execution')) {
        throw 'ioput byte conversion APIs or tests are missing from tutorial'
    }
    if (-not $standardHtml.Contains('object::int_bytes(42)') -or
        -not $standardHtml.Contains('object::bytes_int(data)') -or
        -not $standardHtml.Contains('bytes_float') -or
        -not $standardHtml.Contains('bytes_string') -or
        -not $standardHtml.Contains('binary_bytes_aot_execution')) {
        throw 'Binary object conversion APIs, examples or tests are missing'
    }
    if (-not $standardHtml.Contains('cpp::crc32(a:List&lt;byte&gt;): int') -or
        -not $standardHtml.Contains('text.bytes()') -or
        -not $standardHtml.Contains('object::string_bytes(text)') -or
        -not $standardHtml.Contains('3421780262') -or
        -not $standardHtml.Contains('axiom_native_builtin_67') -or
        -not $standardHtml.Contains('axiom_native_builtin_68') -or
        -not $standardHtml.Contains('crc32_aot_execution')) {
        throw 'CRC32 and string byte conversion APIs, vectors or deployment are missing'
    }
    if (-not $osHtml.Contains('os::sleep(a:int): void') -or
        -not $osHtml.Contains('os::sleep(1000)') -or
        -not $osHtml.Contains('axiom_native_builtin_66') -or
        -not $osHtml.Contains('os_sleep_aot_execution')) {
        throw 'os.sleep signature, example, deployment or tests are missing'
    }
    if (-not $osHtml.Contains('os::radom(bound:int): int') -or
        -not $osHtml.Contains('SplitMix64') -or
        -not $osHtml.Contains('axiom_native_builtin_65') -or
        -not $osHtml.Contains('os_radom_aot_execution')) {
        throw 'os.radom signature, generation method, deployment or tests are missing'
    }
    $functionsFts = [IO.File]::ReadAllText((Join-Path $temporaryDirectory 'functions.fts'))
    $functionsHtml = [IO.File]::ReadAllText((Join-Path $temporaryDirectory 'functions.html'))
    $inlineConstFts = [IO.File]::ReadAllText((Join-Path $temporaryDirectory 'inline-and-const.fts'))
    $inlineConstHtml = [IO.File]::ReadAllText((Join-Path $temporaryDirectory 'inline-and-const.html'))
    $interpolationHtml = [IO.File]::ReadAllText((Join-Path $temporaryDirectory 'string-interpolation.html'))
    if (-not $indexHtml.Contains('href="string-interpolation.html"')) {
        throw 'String interpolation tutorial is missing from the index'
    }
    foreach ($required in @('表达式', '512', 'NullReferenceException', 'const', 'AxiomStd', '{{', '}}')) {
        if (-not $interpolationHtml.Contains($required)) {
            throw "Missing interpolation documentation topic: $required"
        }
    }
    if (-not $inlineConstHtml.Contains('func digit:const public inline str()') -or
        -not $inlineConstHtml.Contains('任意排列')) {
        throw 'Flexible function modifier order is not documented'
    }
    if (-not $indexHtml.Contains('href="inline-and-const.html"') -or
        -not $functionsHtml.Contains('inline-and-const.html') -or
        -not $inlineConstFts.Contains('func answer:inline const int()') -or
        -not $inlineConstHtml.Contains('func add:public const int(number:int)') -or
        -not $inlineConstHtml.Contains('100000') -or
        -not $inlineConstHtml.Contains('4096') -or
        -not $inlineConstHtml.Contains('source_required') -or
        -not $inlineConstHtml.Contains('inline_const_documentation')) {
        throw 'Standalone inline/const tutorial, links, examples or restrictions are missing'
    }
    if (-not $functionsFts.Contains('func twice:inline int(number:int)') -or
        -not $functionsHtml.Contains('func sum:const int(count:int)') -or
        -not $functionsHtml.Contains('func add:public const int(number:int)') -or
        -not $functionsHtml.Contains('compile_time_aot_execution') -or
        -not $functionsHtml.Contains('100000')) {
        throw 'Inline expansion, readonly const methods or compile-time limits are missing'
    }
    if (-not $osHtml.Contains('os::command(command:str): int') -or
        -not $osHtml.Contains('axiom_native_builtin_64') -or
        -not $osHtml.Contains('os_command_aot_execution')) {
        throw 'os.command signature, deployment or tests are missing from the tutorial'
    }
    if (-not $practicalHtml.Contains('std::Process::run') -or
        -not $practicalHtml.Contains('std::Text') -or
        -not $practicalHtml.Contains('std::Numbers') -or
        -not $practicalHtml.Contains('std::IntStack') -or
        -not $practicalHtml.Contains('std::StringQueue') -or
        -not $practicalHtml.Contains('build.ps1 -Native') -or
        -not $indexHtml.Contains('href="practical-standard-library.html"')) {
        throw 'Practical library APIs or build instructions are missing'
    }
    if (-not $aotHtml.Contains('AXBIN 1.3') -or
        -not $aotHtml.Contains('keep, checked') -or
        -not $aotHtml.Contains('bytecode_post_generation_optimizer')) {
        throw 'Post-generation optimization or bytecode version documentation is missing'
    }
    if (-not $aotHtml.Contains('AxiomStd.dll') -or
        -not $aotHtml.Contains('dlvsym') -or
        -not $aotHtml.Contains('List&lt;byte&gt;')) {
        throw 'Native standard-library deployment or ABI documentation is missing'
    }
    if (-not $classesFts.Contains('friend function ::audit;')) {
        throw 'Friend declarations are missing from classes.fts'
    }
    if (-not $classesHtml.Contains('friend method ::tools::Reader::read;')) {
        throw 'Friend declarations are missing from classes.html'
    }
    if (-not $indexHtml.Contains('href="classes.html"')) {
        throw 'The generated index does not link to classes.html'
    }
    if (-not $performanceHtml.Contains('functions_10000') -or
        -not $performanceHtml.Contains('完整 AOT') -or
        -not $performanceHtml.Contains('原生 AOT')) {
        throw 'The performance table content was not preserved'
    }

    Write-Host "FTS documentation test passed: $rstCount chapters"
} finally {
    if (Test-Path -LiteralPath $temporaryDirectory) {
        Remove-Item -LiteralPath $temporaryDirectory -Recurse -Force
    }
}

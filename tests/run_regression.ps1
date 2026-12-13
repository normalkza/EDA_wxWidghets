param([switch]$WithoutDebugSymbols, [switch]$PetIntegration, [switch]$SkillIntegration, [switch]$OfflineIntegration, [switch]$VerilogIntegration, [switch]$RealVerilog, [switch]$RoutingOnly)
$ErrorActionPreference = 'Stop'
if ($RealVerilog) { $VerilogIntegration = $true }
$repoRoot = Split-Path -Parent $PSScriptRoot
$buildDir = if ($PetIntegration) { Join-Path $PSScriptRoot 'build\pet' } elseif ($SkillIntegration) { Join-Path $PSScriptRoot 'build\skills' } elseif ($OfflineIntegration) { Join-Path $PSScriptRoot 'build\offline' } elseif ($VerilogIntegration) { Join-Path $PSScriptRoot 'build\verilog' } else { Join-Path $PSScriptRoot 'build' }
$entrySource = if ($PetIntegration) { 'tests\pet_regression.cpp' } elseif ($SkillIntegration) { 'tests\skill_integration.cpp' } elseif ($OfflineIntegration) { 'tests\offline_regression.cpp' } elseif ($VerilogIntegration) { 'tests\verilog_regression.cpp' } else { 'tests\gate_regression.cpp' }
$testTarget = if ($PetIntegration) { 'pet_regression' } elseif ($SkillIntegration) { 'skill_integration' } elseif ($OfflineIntegration) { 'offline_regression' } elseif ($VerilogIntegration) { 'verilog_regression' } else { 'gate_regression' }
New-Item -ItemType Directory -Path $buildDir -Force | Out-Null
[xml]$project = Get-Content -LiteralPath (Join-Path $repoRoot 'wx_demo.vcxproj') -Raw
$namespace = $project.DocumentElement.NamespaceURI
$manager = [System.Xml.XmlNamespaceManager]::new($project.NameTable)
$manager.AddNamespace('m', $namespace)
foreach ($item in @($project.SelectNodes('//m:ItemGroup/m:ClCompile | //m:ItemGroup/m:ClInclude | //m:ItemGroup/m:Image', $manager))) {
    $item.ParentNode.RemoveChild($item) | Out-Null
}
$sources = $project.CreateElement('ItemGroup', $namespace)
$assistantSources = @('wx_demo\PetWebView.cpp', 'wx_demo\AiSession.cpp', 'wx_demo\OfflineAssistant.cpp', 'wx_demo\VerilogWorkspace.cpp', 'wx_demo\VerilogToCircuit.cpp', 'wx_demo\VerilogRunner.cpp', 'wx_demo\VerilogFrame.cpp', 'wx_demo\StartupDialog.cpp', 'wx_demo\AiApiClient.cpp', 'wx_demo\AiAssistantDialog.cpp', 'wx_demo\AiCircuitExecutor.cpp', 'wx_demo\AdderLayout.cpp', 'wx_demo\AiCircuitPatch.cpp', 'wx_demo\CanvasAssistant.cpp',
    'wx_demo\TutorialManager.cpp', 'wx_demo\TutorialOverlay.cpp', 'wx_demo\GedaNetlistExporter.cpp',
    'wx_demo\KiCadNetlistExporter.cpp', 'wx_demo\KiCadSchematicExporter.cpp')
foreach ($sourcePath in ($assistantSources + @('wx_demo\KiCadSExpr.cpp', 'wx_demo\KiCadPcbImporter.cpp', 'wx_demo\PcbCanvas.cpp', 'wx_demo\PcbAutoRouter.cpp', 'wx_demo\PcbFrame.cpp', 'wx_demo\MainFrame.cpp', 'wx_demo\MenuBar.cpp', 'wx_demo\WaveformPanel.cpp', 'wx_demo\InputWaveformDialog.cpp', 'wx_demo\SimulationPanel.cpp', 'wx_demo\DigitalSimulator.cpp', 'wx_demo\TraceRecorder.cpp', 'wx_demo\CanvasTiming.cpp', 'wx_demo\ComponentRegistry.cpp', 'wx_demo\TopologyRules.cpp', 'wx_demo\Connectivity.cpp', 'wx_demo\SimulationSnapshot.cpp', 'wx_demo\Theme.cpp', 'wx_demo\Canvas.cpp', 'wx_demo\CanvasWiring.cpp', 'wx_demo\CanvasDocument.cpp', 'wx_demo\Circuit.cpp', 'wx_demo\CircuitValidation.cpp', 'wx_demo\CircuitFile.cpp', 'wx_demo\Wire.cpp', 'wx_demo\PropertyPanel.cpp', 'wx_demo\SelectionState.cpp', 'wx_demo\Toolbox.cpp', 'wx_demo\ToolBar.cpp', $entrySource))) {
    $item = $project.CreateElement('ClCompile', $namespace)
    $item.SetAttribute('Include', (Join-Path $repoRoot $sourcePath))
    $sources.AppendChild($item) | Out-Null
}
$project.DocumentElement.AppendChild($sources) | Out-Null
foreach ($includes in $project.SelectNodes('//m:ClCompile/m:AdditionalIncludeDirectories', $manager)) {
    $includes.InnerText = (Join-Path $repoRoot 'wx_demo') + ';' + $includes.InnerText
}
foreach ($subsystem in $project.SelectNodes('//m:Link/m:SubSystem', $manager)) {
    $subsystem.InnerText = 'Console'
}
if ($WithoutDebugSymbols) {
    foreach ($info in $project.SelectNodes('//m:Link/m:GenerateDebugInformation', $manager)) { $info.InnerText = 'false' }
    foreach ($compile in $project.SelectNodes('//m:ItemDefinitionGroup/m:ClCompile', $manager)) {
        $info = $project.CreateElement('DebugInformationFormat', $namespace)
        $info.InnerText = 'OldStyle'
        $compile.AppendChild($info) | Out-Null
    }
    $settings = $project.CreateElement('PropertyGroup', $namespace)
    $incremental = $project.CreateElement('LinkIncremental', $namespace)
    $incremental.InnerText = 'false'
    $settings.AppendChild($incremental) | Out-Null
    $project.DocumentElement.AppendChild($settings) | Out-Null
}
$testProject = Join-Path $buildDir ($testTarget + '.vcxproj')
$testGuard = $project.CreateElement('Import', $namespace)
$testGuard.SetAttribute('Project', (Join-Path $repoRoot 'build\ExecutableIntegrity.targets'))
$project.DocumentElement.AppendChild($testGuard) | Out-Null
$project.Save($testProject)
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$msbuildPath = & $vswhere -latest -products '*' -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
if (!$msbuildPath) { throw '未找到 Visual Studio MSBuild。' }
$vsInstall = & $vswhere -latest -products '*' -requires Microsoft.Component.MSBuild -property installationPath
Import-Module (Join-Path $vsInstall 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
Enter-VsDevShell -VsInstallPath $vsInstall -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
& $msbuildPath $testProject /t:Build /p:Configuration=Debug /p:Platform=x64 /p:PostBuildEventUseInBuild=false "/p:TargetName=$testTarget" "/p:OutDir=$buildDir\bin\" "/p:IntDir=$buildDir\obj\" /m /v:minimal /nologo
if ($LASTEXITCODE -ne 0) { throw '回归测试编译失败。' }
New-Item -ItemType Directory -Path (Join-Path $buildDir 'bin\res') -Force | Out-Null
Get-ChildItem -LiteralPath (Join-Path $repoRoot 'wx_demo\res') | Copy-Item -Destination (Join-Path $buildDir 'bin\res') -Recurse -Force
if ($SkillIntegration) {
    & py -X utf8 -B (Join-Path $PSScriptRoot 'run_skill_integration.py') (Join-Path $buildDir "bin\$testTarget.exe")
} elseif ($RealVerilog) {
    & (Join-Path $buildDir "bin\$testTarget.exe") --real-tools (Join-Path $repoRoot 'tools\iverilog\bin\iverilog.exe')
} elseif ($RoutingOnly) {
    & (Join-Path $buildDir "bin\$testTarget.exe") --routing-only
} else {
    & (Join-Path $buildDir "bin\$testTarget.exe")
}
if ($LASTEXITCODE -ne 0) { throw '回归测试未通过。' }

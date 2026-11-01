'use strict';
const { test } = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { execFileSync } = require('node:child_process');
const { resolveTool, plan } = require('../server/tools');

test('tool lookup uses PATH, preserves spaces and supports explicit overrides', () => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'axiom tools '));
  try {
    for (const name of ['axiomc', 'axiom', 'axiom-aot', 'custom']) fs.writeFileSync(path.join(root, name + '.exe'), '');
    const environment = { Path: root };
    for (const [kind, name] of [['compiler', 'axiomc'], ['runtime', 'axiom'], ['aot', 'axiom-aot']]) {
      assert.equal(resolveTool(kind, undefined, environment, 'win32'), path.join(root, name + '.exe'));
    }
    assert.equal(resolveTool('compiler', 'axiomc', { ...environment, AXIOM_COMPILER: path.join(root, 'custom.exe') }, 'win32'), path.join(root, 'custom.exe'));
    assert.equal(resolveTool('runtime', 'axiom', { AXIOM_RUNTIME: path.join(root, 'custom.exe') }, 'win32'), path.join(root, 'custom.exe'));
    assert.equal(resolveTool('aot', 'axiom-aot', { AXIOM_AOT: path.join(root, 'custom.exe') }, 'win32'), path.join(root, 'custom.exe'));
    assert.equal(resolveTool('runtime', path.join(root, 'custom.exe'), {}, 'win32'), path.join(root, 'custom.exe'));
    assert.throws(() => resolveTool('aot', undefined, { PATH: '' }, 'win32'), /Cannot find axiom-aot in PATH/);
    assert.throws(() => resolveTool('runtime', path.join(root, 'missing.exe'), environment, 'win32'), /does not exist/);
    const source = path.join(root, 'sample & text.ax');
    const steps = plan('run', source, '', {}, environment, 'win32');
    assert.deepEqual(steps.map(step => path.basename(step.command)), ['axiomc.exe', 'axiom.exe']);
    assert.deepEqual(steps[0].args, [source, '-o', source.replace(/\.ax$/, '.axbin')]);
    assert.deepEqual(steps[1].args, [source.replace(/\.ax$/, '.axbin')]);
    const aot = plan('aot', source, '', { libraryPaths: ['shared files'] }, environment, 'win32');
    assert.equal(path.basename(aot[1].command), 'axiom-aot.exe');
    assert.equal(aot[1].args.at(-1), source.replace(/\.ax$/, '.exe'));
    assert.equal(aot[0].args.at(-1), path.join(root, 'shared files'));
    assert.equal(plan('run', source + 'bin', '', {}, environment, 'win32').length, 1);
    assert.throws(() => plan('run', source, 'export\n', {}, environment, 'win32'), /library cannot be run/);
    assert.equal(plan('aot', source, 'export\n', {}, environment, 'win32')[1].args.at(-1), '--library');
    assert.throws(() => plan('compile', source + 'bin', '', {}, environment, 'win32'), /requires an .ax/);
    for (const action of ['compile', 'run', 'aot']) {
      assert.throws(() => plan(action, source.replace(/\.ax$/, '.axi'), '', {}, {}, 'win32'), /interface declarations only/);
    }
  } finally { fs.rmSync(root, { recursive: true, force: true }); }
});

test('real compilation and runtime are found in PATH without configured paths', () => {
  assert.ok(process.env.AXIOM_COMPILER, 'Set AXIOM_COMPILER to the installed compiler');
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'axiom path test '));
  try {
    const source = path.join(root, 'main.ax');
    fs.writeFileSync(source, 'func main:int() { return 0; }');
    const environment = { ...process.env, AXIOM_COMPILER: '', AXIOM_RUNTIME: '', AXIOM_AOT: '' };
    const pathKey = Object.keys(environment).find(key => key.toUpperCase() === 'PATH') || 'PATH';
    environment[pathKey] = path.dirname(process.env.AXIOM_COMPILER) + path.delimiter + (environment[pathKey] || '');
    for (const step of plan('run', source, '', {}, environment)) {
      execFileSync(step.command, step.args, { cwd: step.cwd, env: environment, windowsHide: true });
    }
    assert.ok(fs.existsSync(path.join(root, 'main.axbin')));
    const aot = plan('aot', path.join(root, 'main.axbin'), '', {}, environment);
    assert.match(path.basename(aot[0].command), /^axiom-aot(?:\.exe)?$/);
  } finally { fs.rmSync(root, { recursive: true, force: true }); }
});

'use strict';
const { test } = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { spawn } = require('node:child_process');
const { pathToFileURL } = require('node:url');
const { check, parseDiagnostics } = require('../server/server');

test('SDK diagnostics accept the const snippet and valid bases, and locate malformed literals', async () => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'axiom-const-ide-'));
  const file = path.join(root, 'constants.ax');
  const compilerPath = process.env.AXIOM_COMPILER;
  async function diagnose(text) {
    fs.writeFileSync(file, text);
    return check(file, text, { compilerPath });
  }
  try {
    const snippet = require('../vscodep/snippets/axiom.json')['Readonly constant declaration'];
    assert.equal(snippet.prefix, 'ax-const');
    const declaration = snippet.body.join('\n').replace(/\$\{\d+:([^}]*)\}/g, '$1').replace(/\$\d+/g, '');
    assert.deepEqual(await diagnose(declaration + 'func main:int(){ const modes:int[0x2]={010,0X10}; value ratio:const float=010.5; return limit + modes[0]; }'), []);
    for (const [literal, base] of [['0x', 'hexadecimal'], ['0x1G', 'hexadecimal'], ['089', 'octal']]) {
      const diagnostics = await diagnose(`func main:int(){\n  const bad:int=${literal};\n  return bad;\n}`);
      assert.equal(diagnostics[0]?.severity, 1);
      assert.equal(diagnostics[0]?.range.start.line, 1);
      assert.match(diagnostics[0]?.message, new RegExp(`invalid ${base} integer literal`));
    }
    assert.deepEqual(fs.readdirSync(root), ['constants.ax']);
  } finally { fs.rmSync(root, { recursive: true, force: true }); }
});

test('diagnostic parsing handles Windows paths, warnings and UTF-8 columns', () => {
  const diagnostics = parseDiagnostics('C:\\项目\\a.ax:2:4: warning: shift\r\n  | ^\r\nC:\\项目\\a.ax:1:1: error: bad\n', '', 'abc\n中+x');
  assert.equal(diagnostics.length, 2);
  assert.equal(diagnostics[0].range.start.character, 1);
  assert.equal(diagnostics[0].severity, 2);
  assert.equal(diagnostics[1].severity, 1);
});

test('grammar matches language comment and operator rules', () => {
  const grammar = require('../syntaxes/axiom.tmLanguage.json');
  const firstMatch = text => grammar.patterns.find(p => p.match && new RegExp(p.match).test(text))?.name;
  assert.equal(firstMatch('// comment'), 'comment.line.axiom');
  assert.equal(firstMatch('# comment'), 'comment.line.axiom');
  assert.equal(firstMatch('//='), 'keyword.operator.assignment.axiom');
  assert.equal(firstMatch('fhandle'), 'storage.type.axiom');
});

test('real compiler checks valid, invalid and export sources without project artifacts', async () => {
  const compilerPath = process.env.AXIOM_COMPILER;
  assert.ok(compilerPath, 'Set AXIOM_COMPILER to the built compiler');
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'axiom-ide-test-'));
  try {
    const file = path.join(root, 'space 中文.ax');
    for (const [text, valid] of [
      ['func main:int() { return 0; }', true],
      ['func main:int() { return missing; }', false],
      ['export\nfunc answer:int() { return 42; }', true]
    ]) {
      fs.writeFileSync(file, text);
      const diagnostics = await check(file, text, { compilerPath });
      assert.equal(diagnostics.length === 0, valid, JSON.stringify(diagnostics));
      if (!valid) assert.equal(diagnostics[0].severity, 1);
    }
    assert.deepEqual(fs.readdirSync(root), ['space 中文.ax']);
    const libraries = path.join(root, 'shared');
    fs.mkdirSync(libraries);
    fs.writeFileSync(path.join(libraries, 'answers.ax'), 'export\nfunc answer:int() { return 42; }');
    const imported = 'import answers;\nfunc main:int() { return answer(); }';
    fs.writeFileSync(file, imported);
    assert.deepEqual(await check(file, imported, { compilerPath, libraryPaths: ['shared'] }), []);
    assert.deepEqual(fs.readdirSync(libraries), ['answers.ax']);
    const diagnostics = await check(file, '', { compilerPath: path.join(root, 'missing.exe') });
    assert.match(diagnostics[0].message, /does not exist/);
  } finally { fs.rmSync(root, { recursive: true, force: true }); }
});

test('stdio framing, open/save diagnostics, change/close clearing and shutdown', async () => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'axiom-lsp-test-'));
  const file = path.join(root, 'bad.ax');
  const text = 'func main:int() { return missing; }';
  fs.writeFileSync(file, text);
  const uri = pathToFileURL(file).href;
  const child = spawn(process.execPath, [path.join(__dirname, '../server/server.js')]);
  let buffer = Buffer.alloc(0);
  const messages = [], waiters = [];
  child.stdout.on('data', chunk => {
    buffer = Buffer.concat([buffer, chunk]);
    while (buffer.includes('\r\n\r\n')) {
      const end = buffer.indexOf('\r\n\r\n');
      const length = Number(/Content-Length: (\d+)/.exec(buffer.subarray(0, end).toString())[1]);
      if (buffer.length < end + 4 + length) break;
      messages.push(JSON.parse(buffer.subarray(end + 4, end + 4 + length)));
      buffer = buffer.subarray(end + 4 + length);
      for (const wake of waiters.splice(0)) wake();
    }
  });
  async function next(predicate) {
    const deadline = Date.now() + 20000;
    while (true) {
      const index = messages.findIndex(predicate);
      if (index >= 0) return messages.splice(index, 1)[0];
      assert.ok(Date.now() < deadline, 'LSP response timeout');
      await new Promise(resolve => { const timer = setTimeout(resolve, 100); waiters.push(() => { clearTimeout(timer); resolve(); }); });
    }
  }
  function send(message, fragmented = false) {
    const body = Buffer.from(JSON.stringify({ jsonrpc: '2.0', ...message }));
    const frame = Buffer.concat([Buffer.from(`Content-Length: ${body.length}\r\n\r\n`), body]);
    if (fragmented) { child.stdin.write(frame.subarray(0, 7)); child.stdin.write(frame.subarray(7)); }
    else child.stdin.write(frame);
  }
  try {
    send({ id: 1, method: 'initialize', params: { initializationOptions: { compilerPath: process.env.AXIOM_COMPILER } } }, true);
    const capabilities = (await next(m => m.id === 1)).result.capabilities;
    assert.equal(capabilities.textDocumentSync.change, 1);
    assert.ok(capabilities.completionProvider.triggerCharacters.includes('.'));
    send({ method: 'textDocument/didOpen', params: { textDocument: { uri, version: 1, text } } });
    assert.equal((await next(m => m.method === 'textDocument/publishDiagnostics')).params.diagnostics[0].severity, 1);
    const fixed = 'func main:int() { return 0; }';
    send({ method: 'textDocument/didChange', params: { textDocument: { uri, version: 2 }, contentChanges: [{ text: fixed }] } });
    assert.deepEqual((await next(m => m.method === 'textDocument/publishDiagnostics')).params.diagnostics, []);
    fs.writeFileSync(file, fixed);
    send({ method: 'textDocument/didSave', params: { textDocument: { uri } } });
    assert.deepEqual((await next(m => m.method === 'textDocument/publishDiagnostics')).params.diagnostics, []);
    // Suggestions must use the dirty buffer, without invoking the compiler or saving.
    const unsaved = 'func main:int(){value current:int?=None; value text:str=$"item={current.ha}";}';
    send({ method: 'textDocument/didChange', params: { textDocument: { uri, version: 3 }, contentChanges: [{ text: unsaved }] } });
    assert.deepEqual((await next(m => m.method === 'textDocument/publishDiagnostics')).params.diagnostics, []);
    send({ id: 4, method: 'textDocument/completion', params: { textDocument: { uri }, position: { line: 0, character: unsaved.indexOf('.ha') + 3 } } });
    assert.deepEqual((await next(m => m.id === 4)).result.map(x => x.label), ['has_value']);
    send({ method: 'textDocument/didClose', params: { textDocument: { uri } } });
    assert.deepEqual((await next(m => m.method === 'textDocument/publishDiagnostics')).params.diagnostics, []);
    send({ id: 5, method: 'textDocument/completion', params: { textDocument: { uri }, position: { line: 0, character: 0 } } });
    assert.deepEqual((await next(m => m.id === 5)).result, []);
    // A compile started immediately before close must never republish stale errors.
    fs.writeFileSync(file, text);
    send({ method: 'textDocument/didOpen', params: { textDocument: { uri, version: 4, text } } });
    send({ method: 'textDocument/didClose', params: { textDocument: { uri } } });
    assert.deepEqual((await next(m => m.method === 'textDocument/publishDiagnostics')).params.diagnostics, []);
    await new Promise(resolve => setTimeout(resolve, 200));
    assert.equal(messages.some(m => m.method === 'textDocument/publishDiagnostics' && m.params.diagnostics.length), false);
    send({ id: 2, method: 'unknown' });
    assert.equal((await next(m => m.id === 2)).error.code, -32601);
    send({ id: 3, method: 'shutdown' });
    await next(m => m.id === 3);
    const exited = new Promise(resolve => child.on('exit', resolve));
    send({ method: 'exit' });
    assert.equal(await exited, 0);
  } finally { child.kill(); fs.rmSync(root, { recursive: true, force: true }); }
});

test('nullable tutorial and snippets compile while invalid conversions publish diagnostics', async () => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'axiom-nullable-ide-'));
  const file = path.join(root, 'nullable.ax');
  const compilerPath = process.env.AXIOM_COMPILER;
  async function diagnose(text) {
    fs.writeFileSync(file, text);
    return check(file, text, { compilerPath });
  }
  try {
    assert.deepEqual(await diagnose(fs.readFileSync(path.join(__dirname, 'fixtures/nullable.ax'), 'utf8')), []);
    const snippets = require('../vscodep/snippets/axiom.json');
    const expand = name => snippets[name].body.join('\n').replace(/\$\{\d+:([^}]*)\}/g, '$1').replace(/\$\d+/g, '');
    assert.deepEqual(await diagnose(expand('Nullable result function') + '\nfunc main:int() { value result:int? = find(true);\n' + expand('Read nullable result') + '\nreturn 0; }'), []);
    for (const statement of [
      'value result:int? = 42;\nvalue plain:int = result;',
      'value result:int = None;',
      'value result:void? = None;',
      'value result:int?? = None;',
      'value result:int? = 42; result.has_value = false;',
      'value result:int? = 42; result.value = 0;'
    ]) {
      const diagnostics = await diagnose('func main:int() {\n' + statement + '\nreturn 0; }');
      assert.ok(diagnostics.some(d => d.severity === 1), statement);
      // Some compiler type-construction errors have no source position and use line 0.
      assert.ok(diagnostics.every(d => d.range.start.line >= 0 && d.range.start.line <= 4), JSON.stringify(diagnostics));
    }
    assert.deepEqual(fs.readdirSync(root), ['nullable.ax']);
  } finally { fs.rmSync(root, { recursive: true, force: true }); }
});

test('AXI checks validate signatures without loading libraries or producing project artifacts', async () => {
  const compilerPath = process.env.AXIOM_COMPILER;
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'axiom-axi-test-'));
  try {
    const file = path.join(root, '声明 file.axi');
    const cases = [
      ['func main:void();\nfunc add:int(a:int,b:int);', true],
      ['func mix:float(a:int,b:float,c:bool,d:byte);\nfunc echo:str(a:str);', true],
      ['func add:int(a:int,b:int) { return a+b; }', false],
      ['func bad:int(a:List<int>);', false],
      ['func bad:int?(a:int);', false],
      ['func bad:int(a:int?);', false],
      ['export;\nfunc add:int(a:int,b:int);', false],
      ['func too_many:int(a:int,b:int,c:int,d:int,e:int);', false],
      ['class Invalid {}', false],
      ['value invalid:const int=1;', false],
      ['from local import invalid;', false],
      ['func add:int(a:int,b:int)', false]
    ];
    for (const [text, valid] of cases) {
      fs.writeFileSync(file, text);
      const diagnostics = await check(file, text, { compilerPath });
      assert.equal(diagnostics.length === 0, valid, JSON.stringify(diagnostics));
      if (!valid) assert.equal(diagnostics[0].severity, 1);
    }
    assert.deepEqual(fs.readdirSync(root), ['声明 file.axi']);
    // An existing source with the same name must not hide errors in this AXI editor.
    const source = path.join(root, '声明 file.ax');
    fs.writeFileSync(source, 'export; func add:int(a:int,b:int){return a+b;}');
    const invalid = '\n\nfunc broken:int(a:List<int>);';
    fs.writeFileSync(file, invalid);
    const diagnostics = await check(file, invalid, { compilerPath });
    assert.equal(diagnostics[0].range.start.line, 2);
    assert.match(diagnostics[0].message, /parameters must be/);
    assert.deepEqual(fs.readdirSync(root).sort(), ['声明 file.ax', '声明 file.axi'].sort());
  } finally { fs.rmSync(root, { recursive: true, force: true }); }
});

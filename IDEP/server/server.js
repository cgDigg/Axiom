'use strict';
// Dependency-free LSP transport shared by both editors. stdout is protocol only.
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { fileURLToPath } = require('node:url');
const { execFile } = require('node:child_process');
const { resolveTool, isLibrary } = require('./tools');
const { complete } = require('./completion');

function parseDiagnostics(output, file, text) {
  const lines = text.split(/\r?\n/);
  const result = [];
  for (const match of output.matchAll(/^(.+):(\d+):(\d+): (error|warning): (.+)$/gm)) {
    const line = Math.min(Math.max(0, Number(match[2]) - 1), lines.length - 1);
    // Compiler columns count UTF-8 bytes; LSP uses UTF-16 code units.
    const character = Buffer.from(lines[line]).subarray(0, Number(match[3]) - 1).toString().length;
    result.push({ range: { start: { line, character }, end: { line, character: Math.min(character + 1, lines[line].length) } },
      severity: match[4] === 'error' ? 1 : 2, source: 'axiomc', message: match[5].trim() });
  }
  return result;
}

async function check(file, text, settings = {}) {
  const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'axiom-ide-'));
  try {
    const declaration = path.extname(file).toLowerCase() === '.axi';
    let input = file;
    if (declaration) {
      // Import a private copy so a sibling .ax cannot shadow this declaration file.
      // A library wrapper needs no main(), and never loads or executes the declared library.
      fs.writeFileSync(path.join(directory, 'axiom_ide_interface.axi'), text);
      input = path.join(directory, 'check.ax');
      fs.writeFileSync(input, 'export;\nfrom local import axiom_ide_interface;\n');
    }
    const args = [input, '-o', path.join(directory, 'check.axbin')];
    if (declaration || isLibrary(text)) args.push('--library');
    for (const entry of settings.libraryPaths || []) args.push('-I', path.resolve(path.dirname(file), entry));
    const output = await new Promise(resolve => {
      execFile(resolveTool('compiler', settings.compilerPath), args,
        { cwd: path.dirname(file), timeout: 15000, maxBuffer: 2 * 1024 * 1024, windowsHide: true },
        (error, stdout, stderr) => resolve({ error, stderr }));
    }).catch(error => ({ error, stderr: '' }));
    const diagnostics = parseDiagnostics(output.stderr || '', file, text);
    if (output.error && !diagnostics.length) diagnostics.push({
      range: { start: { line: 0, character: 0 }, end: { line: 0, character: 0 } },
      severity: 1, source: 'axiomc', message: declaration && /local library not found: axiom_ide_interface/.test(output.stderr)
        ? 'AXI declaration checks require Axiom SDK 1.17 or newer. Update axiomc or set axiom.compilerPath.'
        : (output.stderr || output.error.message).trim()
    });
    return diagnostics;
  } finally { fs.rmSync(directory, { recursive: true, force: true }); }
}

function serve() {
  let buffer = Buffer.alloc(0), settings = {}, shutdown = false;
  const documents = new Map();
  const send = message => {
    const body = Buffer.from(JSON.stringify({ jsonrpc: '2.0', ...message }));
    process.stdout.write(`Content-Length: ${body.length}\r\n\r\n`);
    process.stdout.write(body);
  };
  const publish = (uri, diagnostics, version) => send({ method: 'textDocument/publishDiagnostics', params: { uri, diagnostics, version } });
  async function validate(uri) {
    const state = documents.get(uri);
    if (!state || !uri.startsWith('file:')) return;
    const generation = ++state.generation;
    try {
      const file = fileURLToPath(uri);
      // Never report diagnostics from the disk against a dirty editor buffer.
      if (fs.readFileSync(file, 'utf8') !== state.text) return;
      const diagnostics = await check(file, state.text, settings);
      if (documents.get(uri) === state && state.generation === generation) publish(uri, diagnostics, state.version);
    } catch (error) {
      if (documents.get(uri) === state && state.generation === generation)
        send({ method: 'window/logMessage', params: { type: 1, message: String(error) } });
    }
  }
  function receive(message) {
    const p = message.params || {};
    switch (message.method) {
      case 'initialize':
        settings = p.initializationOptions || {};
        send({ id: message.id, result: { capabilities: {
          textDocumentSync: { openClose: true, change: 1, save: true },
          completionProvider: { resolveProvider: false, triggerCharacters: ['.', ':', '$', '@'] }
        }, serverInfo: { name: 'Axiom', version: '0.1.11' } } });
        break;
      case 'workspace/didChangeConfiguration':
        settings = p.settings?.axiom || p.settings || {};
        for (const uri of documents.keys()) void validate(uri);
        break;
      case 'textDocument/didOpen':
        documents.set(p.textDocument.uri, { text: p.textDocument.text,
          languageId: p.textDocument.languageId || (/\.axi$/i.test(p.textDocument.uri) ? 'axiom-interface' : 'axiom'),
          version: p.textDocument.version, generation: 0 });
        void validate(p.textDocument.uri);
        break;
      case 'textDocument/didChange': {
        const state = documents.get(p.textDocument.uri);
        if (state) {
          state.text = p.contentChanges.at(-1).text;
          state.version = p.textDocument.version;
          ++state.generation;
          publish(p.textDocument.uri, [], state.version);
        }
        break;
      }
      case 'textDocument/didSave': void validate(p.textDocument.uri); break;
      case 'textDocument/didClose':
        documents.delete(p.textDocument.uri);
        publish(p.textDocument.uri, []);
        break;
      case 'textDocument/completion': {
        const state = documents.get(p.textDocument?.uri);
        send({ id: message.id, result: state ? complete(state.text, p.position, state.languageId) : [] });
        break;
      }
      case 'shutdown': shutdown = true; send({ id: message.id, result: null }); break;
      case 'exit': process.exit(shutdown ? 0 : 1); break;
      default:
        if (message.id !== undefined) send({ id: message.id, error: { code: -32601, message: 'Method not found' } });
    }
  }
  process.stdin.on('data', chunk => {
    buffer = Buffer.concat([buffer, chunk]);
    while (true) {
      const end = buffer.indexOf('\r\n\r\n');
      if (end < 0) return;
      const header = /Content-Length: (\d+)/i.exec(buffer.subarray(0, end).toString());
      if (!header || Number(header[1]) > 16 * 1024 * 1024) process.exit(1);
      const length = Number(header[1]);
      if (buffer.length < end + 4 + length) return;
      const body = buffer.subarray(end + 4, end + 4 + length);
      buffer = buffer.subarray(end + 4 + length);
      try { receive(JSON.parse(body.toString('utf8'))); }
      catch (error) { send({ id: null, error: { code: -32700, message: String(error) } }); }
    }
  });
  process.stdin.on('end', () => process.exit(0));
}
if (require.main === module) serve();
module.exports = { check, parseDiagnostics };

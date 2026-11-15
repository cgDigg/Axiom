'use strict';
const fs = require('node:fs');
const path = require('node:path');
const names = { compiler: 'axiomc', runtime: 'axiom', aot: 'axiom-aot' };
const variables = { compiler: 'AXIOM_COMPILER', runtime: 'AXIOM_RUNTIME', aot: 'AXIOM_AOT' };

function resolveTool(kind, configured, environment = process.env, platform = process.platform) {
  const name = names[kind];
  if (!name) throw new Error(`Unknown Axiom tool: ${kind}`);
  const requested = (configured && configured !== name ? configured : environment[variables[kind]]) || name;
  const exists = candidate => {
    try {
      if (!fs.statSync(candidate).isFile()) return false;
      fs.accessSync(candidate, platform === 'win32' ? fs.constants.F_OK : fs.constants.X_OK);
      return true;
    } catch { return false; }
  };
  if (path.isAbsolute(requested) || /[/\\]/.test(requested)) {
    if (exists(requested)) return path.resolve(requested);
    throw new Error(`Axiom tool does not exist or is not executable: ${requested}`);
  }
  const pathValue = Object.entries(environment).find(([key]) => key.toUpperCase() === 'PATH')?.[1] || '';
  const suffixes = platform === 'win32' && !path.extname(requested) ? ['.exe', '.com'] : [''];
  for (const directory of pathValue.split(platform === 'win32' ? ';' : ':').filter(Boolean)) {
    for (const suffix of suffixes) {
      const candidate = path.resolve(directory.replace(/^"|"$/g, ''), requested + suffix);
      if (exists(candidate)) return candidate;
    }
  }
  throw new Error(`Cannot find ${requested} in PATH. Add the Axiom SDK bin directory to PATH and restart the editor.`);
}

function isLibrary(text) {
  return /^\s*(?:(?:#[^\n]*|\/\/[^\n]*)\s*)*export\b/.test(text);
}

function plan(action, file, text = '', settings = {}, environment = process.env, platform = process.platform) {
  if (!['compile', 'run', 'aot'].includes(action)) throw new Error('Unknown Axiom action');
  const extension = path.extname(file).toLowerCase();
  if (extension === '.axi') throw new Error('An .axi file contains interface declarations only. Compile or run the .ax application that imports it.');
  if (!['.ax', '.axbin'].includes(extension) || (action === 'compile' && extension !== '.ax')) {
    throw new Error('Compile requires an .ax file; run and AOT accept .ax or .axbin files.');
  }
  const library = extension === '.ax' && isLibrary(text);
  if (action === 'run' && library) throw new Error('An export library cannot be run as an application.');
  const base = file.slice(0, -extension.length);
  const bytecode = base + '.axbin';
  const cwd = path.dirname(file);
  const steps = [];
  if (extension === '.ax') {
    const args = [file, '-o', bytecode];
    if (library) args.push('--library');
    for (const entry of settings.libraryPaths || []) args.push('-I', path.resolve(cwd, entry));
    steps.push({ command: resolveTool('compiler', settings.compilerPath, environment, platform), args, cwd });
  }
  if (action === 'run') {
    steps.push({ command: resolveTool('runtime', settings.runtimePath, environment, platform), args: [bytecode], cwd });
  } else if (action === 'aot') {
    const suffix = library ? (platform === 'win32' ? '.dll' : platform === 'darwin' ? '.dylib' : '.so') : platform === 'win32' ? '.exe' : '';
    const args = [bytecode, '-o', base + suffix];
    if (library) args.push('--library');
    steps.push({ command: resolveTool('aot', settings.aotPath, environment, platform), args, cwd });
  }
  return steps;
}
module.exports = { resolveTool, isLibrary, plan };

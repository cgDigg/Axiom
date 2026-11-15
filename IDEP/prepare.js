'use strict';
const fs = require('node:fs');
const path = require('node:path');
for (const editor of ['vscodep', 'visualstudio']) {
  for (const [source, target] of [['server', 'server'], ['syntaxes', editor === 'visualstudio' ? 'Grammars' : 'syntaxes']]) {
    fs.cpSync(path.join(__dirname, source), path.join(__dirname, editor, target), { recursive: true });
  }
}

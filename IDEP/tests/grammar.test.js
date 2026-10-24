'use strict';
const { test } = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const textmate = require('../vscodep/node_modules/vscode-textmate');
const oniguruma = require('../vscodep/node_modules/vscode-oniguruma');

const grammarReady = (async () => {
  const wasm = fs.readFileSync(require.resolve('../vscodep/node_modules/vscode-oniguruma/release/onig.wasm'));
  await oniguruma.loadWASM(wasm.buffer.slice(wasm.byteOffset, wasm.byteOffset + wasm.byteLength));
  const registry = new textmate.Registry({
    onigLib: Promise.resolve({
      createOnigScanner: patterns => new oniguruma.OnigScanner(patterns),
      createOnigString: text => new oniguruma.OnigString(text)
    }),
    loadGrammar: async () => JSON.parse(fs.readFileSync(path.join(__dirname, '../syntaxes/axiom.tmLanguage.json'), 'utf8'))
  });
  return registry.loadGrammar('source.axiom');
})();

async function tokens(source) {
  const grammar = await grammarReady;
  let stack = textmate.INITIAL;
  const result = [];
  for (const line of source.split('\n')) {
    const tokenized = grammar.tokenizeLine(line, stack);
    stack = tokenized.ruleStack;
    result.push(...tokenized.tokens.map(token => ({ text: line.slice(token.startIndex, token.endIndex), scopes: token.scopes })));
  }
  return result;
}

function hasToken(result, text, scope) {
  assert.ok(result.some(token => token.text === text && token.scopes.includes(scope)), `${text} must have ${scope}: ${JSON.stringify(result)}`);
}

test('TextMate classifies declarations, variables, members and generic calls', async () => {
  const result = await tokens('func add:int(left:int, int right) {\nvalue total:int = left + right;\nself.total = add(total, 1);\nreturn choose<int>(total);\n}\nfunction main:int() {}\nmethod run:void() {}\nclass Widget {}\nenum Color {}');
  for (const name of ['add', 'choose', 'main', 'run']) hasToken(result, name, 'entity.name.function.axiom');
  for (const name of ['left', 'right', 'total']) hasToken(result, name, 'variable.other.readwrite.axiom');
  hasToken(result, 'total', 'variable.other.property.axiom');
  for (const name of ['Widget', 'Color']) hasToken(result, name, 'entity.name.type.axiom');
  hasToken(result, 'int', 'storage.type.axiom');
});

test('TextMate classifies libraries, import sources and namespace qualifiers', async () => {
  const result = await tokens('import math;\nfrom std import collections;\nfrom local import project_math;\nfrom file import helpers;\nnamespace demo {\nreturn demo::math::answer();\n}');
  for (const name of ['math', 'collections', 'project_math', 'helpers', 'demo']) hasToken(result, name, 'entity.name.namespace.axiom');
  for (const name of ['std', 'local', 'file']) hasToken(result, name, 'keyword.control.axiom');
  hasToken(result, 'answer', 'entity.name.function.axiom');
});

test('TextMate preserves strings, multiline strings, comments and //= operator', async () => {
  const result = await tokens('value text:str = "import math; add(x)\nvalue total:int";\n# func fake:int()\n// import fake;\ntotal //= 2;');
  for (const token of result.filter(token => /fake|import math|value total/.test(token.text))) {
    assert.ok(token.scopes.some(scope => scope.startsWith('string.') || scope.startsWith('comment.')), JSON.stringify(token));
    assert.equal(token.scopes.some(scope => /^(entity|variable)\./.test(scope)), false);
  }
  hasToken(result, '//=', 'keyword.operator.assignment.axiom');
  hasToken(result, 'total', 'variable.other.readwrite.axiom');
});

test('both editor copies use the shared grammar', () => {
  const shared = fs.readFileSync(path.join(__dirname, '../syntaxes/axiom.tmLanguage.json'), 'utf8');
  for (const copy of ['../vscodep/syntaxes/axiom.tmLanguage.json', '../visualstudio/Grammars/axiom.tmLanguage.json']) {
    assert.equal(fs.readFileSync(path.join(__dirname, copy), 'utf8'), shared);
  }
});

test('switch case/default and pass are keywords without consuming identifiers or comments', async () => {
  const result = await tokens('switch(value) {\ncase 1 { pass; }\ncase default { break; }\n}\ncaseName; pass_count;\n"case pass"; // case pass\n# case pass');
  for (const word of ['switch', 'case', 'default', 'pass', 'break']) {
    hasToken(result, word, 'keyword.control.axiom');
  }
  for (const word of ['caseName', 'pass_count']) {
    hasToken(result, word, 'variable.other.readwrite.axiom');
  }
  for (const token of result.filter(token => /case pass/.test(token.text))) {
    assert.ok(token.scopes.some(scope => scope.startsWith('string.') || scope.startsWith('comment.')));
    assert.equal(token.scopes.includes('keyword.control.axiom'), false);
  }
});

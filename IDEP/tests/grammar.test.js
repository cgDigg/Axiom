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
    loadGrammar: async scope => {
      const files = { 'source.axiom': 'axiom', 'source.axiom.interface': 'axiom-interface', 'source.axiom.assembly': 'axiom-assembly', 'source.axiom.symbol': 'axiom-symbol' };
      return files[scope] ? JSON.parse(fs.readFileSync(path.join(__dirname, `../syntaxes/${files[scope]}.tmLanguage.json`), 'utf8')) : null;
    }
  });
  return registry;
})();

async function tokens(source, scope = 'source.axiom') {
  const grammar = await (await grammarReady).loadGrammar(scope);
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

test('gc highlights as a type without consuming longer identifiers, strings or comments', async () => {
  const result = await tokens('value entry:gc; func make:gc() {}\ngcCount; gcache; "gc"; # gc');
  assert.equal(result.filter(x => x.text === 'gc' && x.scopes.includes('storage.type.axiom')).length, 2);
  for (const name of ['gcCount', 'gcache']) hasToken(result, name, 'variable.other.readwrite.axiom');
  hasToken(result, 'gc', 'string.quoted.double.axiom');
  hasToken(result, '# gc', 'comment.line.axiom');
  hasToken(await tokens('make|function|_Fmake|gc|', 'source.axiom.symbol'), 'gc', 'storage.type.axiom.symbol');
});

test('prefix const and integer bases use distinct scopes without changing floats or strings', async () => {
  const result = await tokens('const color:int=0xAAA;\nconst items:int[0X2]={010, -0X10};\nconst ratio:float=010.5;\n.5; 2.; 0; 42; 0755; 089; 0x1G; 0x;\nvalue old:const int=1; func test:const int(){return 0;}\n"const secret:int=0xAA"; # 0xAA 0755\n$"{0xFF + 077}"');
  for (const name of ['color', 'items', 'ratio']) hasToken(result, name, 'variable.other.constant.axiom');
  for (const literal of ['0xAAA', '0X2', '0X10', '0xFF']) hasToken(result, literal, 'constant.numeric.hexadecimal.axiom');
  for (const literal of ['010', '0755', '077']) hasToken(result, literal, 'constant.numeric.octal.axiom');
  for (const literal of ['010.5', '.5', '2.', '0', '42']) hasToken(result, literal, 'constant.numeric.axiom');
  for (const literal of ['089', '0x1G', '0x']) hasToken(result, literal, 'invalid.illegal.numeric.axiom');
  hasToken(result, 'old', 'variable.other.readwrite.axiom');
  hasToken(result, 'const secret:int=0xAA', 'string.quoted.double.axiom');
  hasToken(result, '# 0xAA 0755', 'comment.line.axiom');
});

test('function modifiers and return type highlight in all 120 orders', async () => {
  function permutations(items) {
    return items.length ? items.flatMap((item, i) => permutations(items.filter((_, n) => n !== i)).map(rest => [item, ...rest])) : [[]];
  }
  for (const order of permutations(['public', 'static', 'inline', 'const', 'int'])) {
    const result = await tokens('func digit:' + order.join(' ') + '(number:int){return number;}');
    for (const modifier of ['public', 'static', 'inline', 'const']) hasToken(result, modifier, 'keyword.control.axiom');
    hasToken(result, 'int', 'storage.type.axiom');
    hasToken(result, 'digit', 'entity.name.function.axiom');
  }
});

test('TextMate classifies declarations, variables, members and generic calls', async () => {
  const result = await tokens('func add:int(left:int, int right) {\nvalue total:int = left + right;\nself.total = add(total, 1);\nself.execute(); items.append<int>(total);\nreturn choose<int>(total);\n}\nfunction main:int() {}\nmethod run:void() {}\nclass Widget {}\nenum Color {}');
  for (const name of ['add', 'choose', 'main', 'run', 'execute', 'append']) hasToken(result, name, 'entity.name.function.axiom');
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
  for (const name of ['axiom', 'axiom-interface', 'axiom-assembly', 'axiom-symbol']) {
    const shared = fs.readFileSync(path.join(__dirname, `../syntaxes/${name}.tmLanguage.json`), 'utf8');
    for (const folder of ['vscodep/syntaxes', 'visualstudio/Grammars']) {
      assert.equal(fs.readFileSync(path.join(__dirname, `../${folder}/${name}.tmLanguage.json`), 'utf8'), shared);
    }
  }
});

test('AXI signatures share source type/function highlighting and have declaration-only snippets', async () => {
  const source = fs.readFileSync(path.join(__dirname, '../../src/tools/tests/axi_provider.axi'), 'utf8');
  const result = await tokens(source, 'source.axiom.interface');
  hasToken(result, 'func', 'keyword.control.axiom');
  hasToken(result, 'add', 'entity.name.function.axiom');
  hasToken(result, 'int', 'storage.type.axiom');
  const manifest = require('../vscodep/package.json');
  const contribution = manifest.contributes.snippets.find(item => item.language === 'axiom-interface');
  const snippets = JSON.parse(fs.readFileSync(path.join(__dirname, '../vscodep', contribution.path), 'utf8'));
  const body = snippets['Scalar function signature'].body.join('\n').replace(/\$\{\d+\|([^,|]+)[^}]*\|\}/g, '$1').replace(/\$\{\d+:([^}]*)\}/g, '$1').replace(/\$\d+/g, '').trim();
  assert.equal(body, 'func add:int(a:int, b:int);');
  hasToken(await tokens(body, 'source.axiom.interface'), 'add', 'entity.name.function.axiom');
  const call = await tokens('return lib_math$add(20, 22);');
  hasToken(call, 'lib_math', 'entity.name.namespace.axiom');
  hasToken(call, 'add', 'entity.name.function.axiom');
});

test('nullable declarations, literal, properties and exception follow the 1.18 tutorial', async () => {
  const source = fs.readFileSync(path.join(__dirname, 'fixtures/nullable.ax'), 'utf8');
  const result = await tokens(source + '\nvalue items:List<int?>; value list:List<int>?;\nNoneCount; none; has_value; value item:int;\n"None int? .value NullReferenceException"; // None int? .value\n# None int?');
  hasToken(result, 'None', 'constant.language.axiom');
  hasToken(result, '?', 'storage.modifier.nullable.axiom');
  hasToken(result, 'NullReferenceException', 'support.type.exception.axiom');
  for (const property of ['has_value', 'value']) hasToken(result, property, 'variable.other.property.axiom');
  hasToken(result, 'value', 'keyword.control.axiom');
  for (const identifier of ['NoneCount', 'none', 'has_value', 'item']) hasToken(result, identifier, 'variable.other.readwrite.axiom');
  for (const token of result.filter(token => /None int\?/.test(token.text))) {
    assert.ok(token.scopes.some(scope => scope.startsWith('string.') || scope.startsWith('comment.')));
    assert.equal(token.scopes.includes('constant.language.axiom'), false);
  }
  const symbols = await tokens('find|function|_Ffind__axiom_nullable_1_i|int?|List<int?>', 'source.axiom.symbol');
  hasToken(symbols, '?', 'storage.modifier.nullable.axiom.symbol');
  hasToken(symbols, 'int', 'storage.type.axiom.symbol');
  hasToken(symbols, '_Ffind__axiom_nullable_1_i', 'entity.name.function.symbol.axiom');
});

test('interpolated strings highlight literal text and source expressions separately', async () => {
  const result = await tokens('value text:str = $"hello {user.name} sum={add(total, 2)} nullable={result.has_value} {None}";\n$"{{escaped}} {call({total})} {format("}")} {$"inner {total}"}";\n"plain {total}"; // $"{fake}"');
  for (const text of ['hello ', ' sum=', ' nullable=', 'inner ']) hasToken(result, text, 'string.quoted.double.axiom');
  for (const name of ['user', 'total', 'result']) hasToken(result, name, 'variable.other.readwrite.axiom');
  for (const name of ['add', 'call', 'format']) hasToken(result, name, 'entity.name.function.axiom');
  for (const name of ['name', 'has_value']) hasToken(result, name, 'variable.other.property.axiom');
  hasToken(result, 'None', 'constant.language.axiom');
  hasToken(result, '{', 'punctuation.section.interpolation.begin.axiom');
  hasToken(result, '}', 'punctuation.section.interpolation.end.axiom');
  for (const escape of ['{{', '}}']) hasToken(result, escape, 'constant.character.escape.axiom');
  hasToken(result, 'plain {total}', 'string.quoted.double.axiom');
  hasToken(result, '// $"{fake}"', 'comment.line.axiom');
});

test('interpolation preserves escapes, multiline expression state and nested delimiters', async () => {
  const result = await tokens(String.raw`$"escaped \" \{ {{text}} {add("{quoted}", total)}\ntext {` + '\nresult.value}\nend";\nreturn 0;');
  for (const escape of ['\\"', '\\{', '{{', '}}']) hasToken(result, escape, 'constant.character.escape.axiom');
  hasToken(result, '{quoted}', 'string.quoted.double.axiom');
  hasToken(result, 'value', 'variable.other.property.axiom');
  hasToken(result, 'return', 'keyword.control.axiom');
});

test('documented dynamic interfaces and five annotations have source scopes', async () => {
  const result = await tokens('dimport plugin = "math.dll" {\nfunc add:int(a:int, b:int);\n}\n@debug @hot @unhot @like @unlike\nfunc main:int() { import(path, "plugin"); return plugin::add(20, 22); }\ndimported; @hotter;');
  hasToken(result, 'dimport', 'keyword.control.axiom');
  hasToken(result, 'plugin', 'entity.name.namespace.axiom');
  hasToken(result, 'import', 'keyword.control.axiom');
  for (const annotation of ['@debug', '@hot', '@unhot', '@like', '@unlike']) {
    hasToken(result, annotation, 'storage.type.annotation.axiom');
  }
  hasToken(result, 'dimported', 'variable.other.readwrite.axiom');
  assert.equal(result.some(token => token.text === '@hotter' && token.scopes.includes('storage.type.annotation.axiom')), false);
});

test('inline asm highlights protection instructions only inside the block', async () => {
  const result = await tokens('value a:int=42;\nasm { push a; pop local=a; }\nreturn a;\npush; pop;\n"asm { push a; }"; // @hot dimport');
  hasToken(result, 'asm', 'keyword.control.axiom');
  for (const instruction of ['push', 'pop']) {
    hasToken(result, instruction, 'keyword.control.instruction.axiom.assembly');
    hasToken(result, instruction, 'variable.other.readwrite.axiom');
  }
  hasToken(result, 'local', 'variable.parameter.axiom.assembly');
  hasToken(result, 'return', 'keyword.control.axiom');
  assert.equal(result.some(token => token.text === '// @hot dimport' && token.scopes.includes('storage.type.annotation.axiom')), false);
});

test('complete and legacy axasm syntax has directive, function, label and operand scopes', async () => {
  const result = await tokens('.axasm 1\n.program 1 8 0 0\n.function "identity" "_Fidentityii" 0 1 1 64 0 4 0\n.signature "int" "int"\n.code\npublic func identity:\nentry:\npush local=0\npop local=0\nLLCL 0; RET returns=1\n# push local=1', 'source.axiom.assembly');
  for (const directive of ['.axasm', '.program', '.function', '.signature', '.code']) hasToken(result, directive, 'keyword.control.directive.axiom.assembly');
  hasToken(result, 'identity', 'entity.name.function.axiom.assembly');
  hasToken(result, 'entry', 'entity.name.label.axiom.assembly');
  for (const instruction of ['push', 'pop', 'LLCL', 'RET']) hasToken(result, instruction, 'keyword.control.instruction.axiom.assembly');
  for (const parameter of ['local', 'returns']) hasToken(result, parameter, 'variable.parameter.axiom.assembly');
  hasToken(result, '# push local=1', 'comment.line.axiom.assembly');
});

test('assembly grammar covers all current opcode names and text directives', async () => {
  const source = fs.readFileSync(path.join(__dirname, '../../src/src/cpp/bytecode.cpp'), 'utf8');
  const block = /std::string opcode_name\(OpCode op\)\s*\{([\s\S]*?)auto i =/.exec(source)[1];
  const names = [...block.matchAll(/"([A-Za-z_]+)"/g)].map(match => match[1]);
  const result = await tokens(names.join('\n'), 'source.axiom.assembly');
  for (const name of names) hasToken(result, name, 'keyword.control.instruction.axiom.assembly');
  const directives = fs.readFileSync(path.join(__dirname, '../../src/src/cpp/bytecode_text.cpp'), 'utf8');
  for (const match of directives.matchAll(/name == "(\.[a-z_]+)"/g)) {
    hasToken(await tokens(match[1] + ' 0', 'source.axiom.assembly'), match[1], 'keyword.control.directive.axiom.assembly');
  }
});

test('symbol exports classify record kinds, full symbols, types and separators', async () => {
  const result = await tokens('identity|function|_Fidentityii|int|int\nWidget|class|_CWidget|Widget|\nWidget.value|member|_CWidget_Vvalue|List<byte>|public,0', 'source.axiom.symbol');
  hasToken(result, 'identity', 'entity.name.function.axiom.symbol');
  hasToken(result, 'function', 'keyword.control.axiom.symbol');
  hasToken(result, '_Fidentityii', 'entity.name.function.symbol.axiom');
  hasToken(result, 'Widget', 'entity.name.type.axiom.symbol');
  hasToken(result, 'Widget.value', 'variable.other.axiom.symbol');
  hasToken(result, 'List', 'storage.type.axiom.symbol');
  hasToken(result, '|', 'punctuation.separator.axiom.symbol');
});

test('string escapes protect quoted keywords in source and assembly', async () => {
  const text = String.raw`"hello \" dimport @hot push"`;
  for (const scope of ['source.axiom', 'source.axiom.assembly']) {
    const result = await tokens(text, scope);
    assert.ok(result.some(token => token.text === '\\"' && token.scopes.some(scope => scope.startsWith('constant.character.escape.'))));
    for (const token of result.filter(token => /dimport|@hot|push/.test(token.text))) {
      assert.ok(token.scopes.some(scope => scope.startsWith('string.')));
    }
  }
});

test('VS Code snippets expand to documented dynamic-import and protection constructs', async () => {
  const manifest = require('../vscodep/package.json');
  const contribution = manifest.contributes.snippets.find(item => item.language === 'axiom');
  const snippets = JSON.parse(fs.readFileSync(path.join(__dirname, '../vscodep', contribution.path), 'utf8'));
  const defaults = snippet => snippet.body.join('\n').replace(/\$\{\d+:([^}]*)\}/g, '$1').replace(/\$\d+/g, '');
  const dynamic = await tokens(defaults(snippets['Dynamic library interface']));
  hasToken(dynamic, 'dimport', 'keyword.control.axiom');
  hasToken(dynamic, 'plugin', 'entity.name.namespace.axiom');
  hasToken(dynamic, 'add', 'entity.name.function.axiom');
  const protection = await tokens(defaults(snippets['Protect local slot in asm']));
  for (const instruction of ['push', 'pop']) hasToken(protection, instruction, 'keyword.control.instruction.axiom.assembly');
  const runtime = await tokens(defaults(snippets['Runtime library import']));
  hasToken(runtime, 'import', 'keyword.control.axiom');
  const annotations = await tokens(defaults(snippets['Debug hot function']));
  hasToken(annotations, '@debug', 'storage.type.annotation.axiom');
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

'use strict';
const { test } = require('node:test');
const assert = require('node:assert/strict');
const { complete } = require('../server/completion');

function at(source, language) {
  const offset = source.indexOf('§');
  assert.notEqual(offset, -1);
  const before = source.slice(0, offset).split('\n');
  return complete(source.replace('§', ''), { line: before.length - 1, character: before.at(-1).length }, language);
}
const labels = items => items.map(item => item.label);

test('gc is a source type suggestion and stays out of scalar interface suggestions', () => {
  for (const source of ['value item:g§', 'func make:g§', 'func make:List<g§']) {
    const item = at(source).find(x => x.label === 'gc');
    assert.equal(item?.kind, 7, source);
    assert.equal(item.textEdit.newText, 'gc');
  }
  assert.ok(!labels(at('func make:g§', 'axiom-interface')).includes('gc'));
  assert.ok(!labels(at('dimport math {func make:g§}')).includes('gc'));
  assert.deepEqual(at('"gc§"'), []);
});

test('prefix const declarations are indexed with the same scope and type as legacy constants', () => {
  const source = 'const limit:int=0X2A; value legacy:const int=0755; func main:int(){ const local:int?=None; {const gone:int=0;} § }';
  const items = at(source);
  for (const [name, type] of [['limit', 'int'], ['legacy', 'int'], ['local', 'int?']]) {
    assert.equal(items.find(x => x.label === name)?.kind, 21);
    assert.equal(items.find(x => x.label === name)?.detail, `const ${name}: ${type}`);
  }
  assert.ok(!labels(items).includes('gone'));
  assert.deepEqual(labels(at('const count:int?=None; count.ha§')), ['has_value']);
  assert.deepEqual(labels(at('namespace config {const mode:int=0755;} config::mo§')), ['mode']);
  assert.deepEqual(labels(at('class Box {const size:public int=0x10;} value b:Box=Box(); b.si§')), ['size']);
});

test('integer and float literals do not leak identifier completion prefixes', () => {
  for (const literal of ['0x§', '0xF§F', '0XFA§', '0x1G§', '075§5', '089§', '010.5§', '.5§', '2.§']) {
    assert.deepEqual(at('const FF:int=1; const data:int=' + literal), [], literal);
  }
  assert.deepEqual(labels(at('const mode:int=0755; $"mode={mo§}"')), ['mode']);
});

test('function headers suggest remaining modifiers around the return type', () => {
  for (const source of ['func digit:public int §', 'func digit:int public §', 'function digit:const int public §']) {
    const suggestions = labels(at(source));
    for (const modifier of ['inline', 'static']) assert.ok(suggestions.includes(modifier), source);
    for (const duplicate of ['int', 'float', 'public', 'private', 'override', 'return']) assert.ok(!suggestions.includes(duplicate), source);
  }
  assert.ok(labels(at('func digit:inline public const §')).includes('str'));
  assert.ok(!labels(at('func digit:private int §')).includes('static'));
  assert.ok(!labels(at('func digit:static int §')).includes('private'));
  assert.ok(labels(at('func digit:static int §')).includes('public'));
  assert.ok(!labels(at('func digit:const int §')).includes('const'));
  assert.ok(labels(at('class Box{} func make:public §')).includes('Box'));
  assert.ok(labels(at('func make:List<§')).includes('int'));
  assert.ok(!labels(at('func make:List<§')).includes('inline'));
  assert.deepEqual(labels(at('func make:§', 'axiom-interface')), ['bool', 'byte', 'float', 'int', 'str', 'void']);
  assert.ok(!labels(at('dimport math {func make:§}')).includes('static'));
});

test('all 120 modifier/type orders retain callable signatures and parameters', () => {
  function permutations(items) {
    return items.length ? items.flatMap((item, i) => permutations(items.filter((_, n) => n !== i)).map(rest => [item, ...rest])) : [[]];
  }
  for (const order of permutations(['public', 'static', 'inline', 'const', 'int'])) {
    const signature = 'digit:' + order.join(' ') + '(number:int)';
    const result = at('func ' + signature + '{num§}');
    assert.equal(result.find(x => x.label === 'number')?.detail, 'parameter number: int', signature);
    const call = at('func ' + signature + '{return number;}\ndig§');
    assert.ok(call[0].detail.includes(order.join(' ')), signature);
  }
});

test('completion suggests prefix-filtered keywords, types, literals and annotations', () => {
  assert.deepEqual(labels(at('ret§')), ['return']);
  assert.ok(labels(at('value x:Li§')).includes('List'));
  assert.deepEqual(labels(at('No§')), ['None']);
  assert.deepEqual(labels(at('@ho§')), ['hot']);
  const axi = labels(at('§', 'axiom-interface'));
  assert.ok(axi.includes('func') && axi.includes('int') && axi.includes('void'));
  for (const forbidden of ['class', 'None', 'List', 'dimport', 'value']) assert.ok(!axi.includes(forbidden));
});

test('buffer index respects local blocks and both parameter syntaxes', () => {
  const source = 'func hidden:void() { value secret:int=1; }\nfunc answer:int(left:int, List<int?> right) { value total:int=left; {value expired:int=1;}\n§\nvalue future:int=2; return total; }';
  const items = at(source);
  for (const name of ['left', 'right', 'total', 'answer', 'hidden']) assert.ok(labels(items).includes(name), name);
  for (const name of ['secret', 'expired', 'future']) assert.ok(!labels(items).includes(name), name);
  assert.match(items.find(x => x.label === 'right').detail, /List<int\?>/);
  assert.equal(at('func run:void() {value result:int=1; res§}')[0].kind, 6);
});

test('class and namespace members use receiver type and preserve access visibility', () => {
  const declarations = 'class Box { value count:public int; value secret:private int; func read:public int(){return self.count;} func change:private void(){} func test:void(){ self.§ } }';
  const self = labels(at(declarations));
  for (const name of ['count', 'secret', 'read', 'change']) assert.ok(self.includes(name));
  const external = declarations.replace('self.§', 'self.count;') + '\nfunc main:void(){value box:Box=Box(); box.§}';
  assert.deepEqual(labels(at(external)), ['count', 'read', 'test']);
  assert.deepEqual(labels(at('namespace math {func add:int(a:int,b:int){return a+b;} }\nmath::ad§')), ['add']);
  assert.deepEqual(labels(at('value unknown:auto=1; unknown.§')), []);
});

test('nullable members use nearest variable and keep language values distinct', () => {
  const source = 'value result:Box=Box(); func main:void(){ value result:int?=None; result.§ }';
  assert.deepEqual(labels(at(source)), ['has_value', 'value']);
  assert.match(at(source).find(x => x.label === 'value').detail, /readonly int/);
  assert.deepEqual(labels(at('value result:List<int>?=None; result.has_§')), ['has_value']);
});

test('strings and comments suppress completion without masking floor assignment', () => {
  for (const source of ['"ret§urn"', "'ret§urn'", '"multi\nret§', '// ret§', '# ret§', '"escaped \\" ret§"']) {
    assert.deepEqual(at(source), [], source);
  }
  assert.deepEqual(labels(at('value n:int=4; n //= 2; ret§')), ['return']);
  assert.ok(!labels(at('"func fake:int() {}"; // value invented:int\n§')).includes('fake'));
});

test('text edits replace a whole identifier with UTF-16 and CRLF positions', () => {
  const items = at('// 😀\r\nfunc main:int(){value result:int=0; res§ult;}');
  const result = items.find(x => x.label === 'result');
  assert.ok(result);
  const line = 'func main:int(){value result:int=0; result;}';
  assert.deepEqual(result.textEdit, { range: { start: { line: 1, character: line.lastIndexOf('result') },
    end: { line: 1, character: line.lastIndexOf('result') + 6 } }, newText: 'result' });
  assert.deepEqual(complete('', { line: 2, character: 0 }), []);
});

test('import aliases are module suggestions without executing or loading libraries', () => {
  assert.deepEqual(labels(at('from local import math;\nlib_ma§')), ['lib_math']);
  assert.deepEqual(labels(at('dimport plugin="missing.dll" {func add:int(a:int,b:int);}\nplu§')), ['plugin']);
  assert.deepEqual(labels(at('dimport plugin="missing.dll" {func add:int(a:int,b:int);}\nplugin::ad§')), ['add']);
  assert.deepEqual(labels(at('dimport plugin {func add:int(a:int,b:int);}\nlib_plugin$ad§')), ['add']);
});

test('interpolated strings complete expressions and nullable members in the dirty buffer', () => {
  assert.deepEqual(labels(at('func main:void(){value result:int?=None; value text:str=$"value={result.ha§}";}')), ['has_value']);
  assert.deepEqual(labels(at('func main:void(){value total:int=1; value text:str=$"sum={tot§}";}')), ['total']);
  assert.deepEqual(labels(at('value result:int?=None; value text:str=$"unclosed {result.ha§')), ['has_value']);
  assert.deepEqual(labels(at('value result:int?=None; $"outer {$"inner {result.ha§}"}"')), ['has_value']);
  const item = at('// 😀\r\nvalue result:int?=None; $"中={result.ha§}"')[0];
  assert.equal(item.textEdit.range.start.line, 1);
  assert.equal(item.textEdit.range.end.character - item.textEdit.range.start.character, 2);
});

test('interpolation text, escaped braces and inner strings stay opaque', () => {
  for (const source of ['$"literal ret§"', '$"{{ret§}}"', '$"{{{1}}} ret§"', '$"\\{ret§}"',
    '$"{format("ret§")}"', '$"{1 // ret§\n}"', '$"{1 # ret§\n}"', '"{ret§}"']) {
    assert.deepEqual(at(source), [], source);
  }
  assert.deepEqual(labels(at('$"literal func fake:int(){}"; ret§')), ['return']);
  assert.deepEqual(labels(at('value result:int?=None; $"{call({result.value})} text {result.ha§}"')), ['has_value']);
  assert.deepEqual(labels(at('value result:int?=None; $"{format("}")} {result.ha§}"')), ['has_value']);
});

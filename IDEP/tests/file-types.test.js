'use strict';
const { test } = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const types = require('../server/file-types.json');
const manifest = require('../vscodep/package.json');
const en = require('../vscodep/package.nls.json');
const zh = require('../vscodep/package.nls.zh-cn.json');

test('source, AXI and compiled formats have localized names and resource icons', () => {
  assert.deepEqual(types.map(type => type.extension), ['ax', 'axi', 'axbin', 'axasm', 'symbol']);
  assert.equal(manifest.icon, 'resource/SICON.png');
  for (const type of types) {
    const language = manifest.contributes.languages.find(language => language.id === type.languageId);
    assert.deepEqual(language.extensions, ['.' + type.extension]);
    assert.equal(language.aliases[0], `%fileType.${type.extension}%`);
    assert.equal(en[`fileType.${type.extension}`], type.en);
    assert.equal(zh[`fileType.${type.extension}`], type['zh-CN']);
    for (const variant of ['light', 'dark']) {
      assert.equal(language.icon[variant], './resource/SICON.png');
      assert.ok(fs.statSync(path.join(__dirname, '../vscodep', language.icon[variant])).size);
    }
  }
});

test('VS Code icon theme and Visual Studio monikers use resource images for all extensions', () => {
  const theme = require('../vscodep/resource/axiom-icon-theme.json');
  const pkgdef = fs.readFileSync(path.join(__dirname, '../visualstudio/Axiom.pkgdef'), 'utf8');
  const imageManifest = fs.readFileSync(path.join(__dirname, '../visualstudio/resource/Axiom.imagemanifest'), 'utf8');
  for (const type of types) {
    assert.equal(theme.fileExtensions[type.extension], 'axiom');
    assert.ok(pkgdef.includes(`ShellFileAssociations\\.${type.extension}`));
  }
  assert.equal(theme.iconDefinitions.axiom.iconPath, './SICON.png');
  assert.ok(imageManifest.includes('$(ManifestFolder)\\SICON.png'));
  assert.ok(imageManifest.includes('C7F94122-FB02-47A4-AF29-B86A26A6972A'));
});

test('plugin icon bytes are the supplied resources in both editors', () => {
  for (const file of ['SICON.png', 'SICON.ico']) {
    const vscode = fs.readFileSync(path.join(__dirname, '../vscodep/resource', file));
    assert.deepEqual(vscode, fs.readFileSync(path.join(__dirname, '../visualstudio/resource', file)));
  }
});

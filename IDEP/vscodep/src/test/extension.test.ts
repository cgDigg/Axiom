import * as assert from 'assert';
import * as fs from 'fs';
import * as os from 'os';
import * as path from 'path';
import * as vscode from 'vscode';

suite('Axiom extension', () => {
    test('loads and publishes compiler diagnostics for an .ax file', async function () {
        this.timeout(20000);
        const extension = vscode.extensions.getExtension('axiom-lang.vscodep');
        assert.ok(extension, 'Axiom extension must be installed');
        assert.ok(process.env.AXIOM_COMPILER, 'Set AXIOM_COMPILER for the IDE test');
        await vscode.workspace.getConfiguration('axiom').update('compilerPath', process.env.AXIOM_COMPILER, vscode.ConfigurationTarget.Global);
        const root = fs.mkdtempSync(path.join(os.tmpdir(), 'axiom-host-test-'));
        const file = path.join(root, 'editor.ax');
        const uri = vscode.Uri.file(file);
        try {
            fs.writeFileSync(file, 'func main:int() { return missing; }');
            const document = await vscode.workspace.openTextDocument(uri);
            assert.strictEqual(document.languageId, 'axiom');
            await extension.activate();
            const deadline = Date.now() + 15000;
            while (!vscode.languages.getDiagnostics(uri).length && Date.now() < deadline) {
                await new Promise(resolve => setTimeout(resolve, 50));
            }
            const diagnostics = vscode.languages.getDiagnostics(uri);
            assert.strictEqual(diagnostics.length, 1);
            assert.strictEqual(diagnostics[0].source, 'axiomc');
            assert.match(diagnostics[0].message, /missing/);
            const edit = new vscode.WorkspaceEdit();
            edit.replace(uri, new vscode.Range(0, 0, document.lineCount, 0), 'func main:int() { return 0; }');
            assert.strictEqual(await vscode.workspace.applyEdit(edit), true);
            await document.save();
            const clearDeadline = Date.now() + 5000;
            while (vscode.languages.getDiagnostics(uri).length && Date.now() < clearDeadline) {
                await new Promise(resolve => setTimeout(resolve, 50));
            }
            assert.deepStrictEqual(vscode.languages.getDiagnostics(uri), []);
        } finally {
            fs.rmSync(root, { recursive: true, force: true });
        }
    });
});

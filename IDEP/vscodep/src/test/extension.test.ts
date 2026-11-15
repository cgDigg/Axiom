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
        assert.strictEqual(extension.packageJSON.icon, 'resource/SICON.png');
        const languages = await vscode.languages.getLanguages();
        for (const language of ['axiom', 'axiom-interface', 'axiom-binary', 'axiom-assembly', 'axiom-symbol']) {
            assert.ok(languages.includes(language), `Missing language registration: ${language}`);
        }
        assert.ok(!extension.packageJSON.contributes.languages[0].aliases[0].startsWith('%'), 'Language labels must be localized');
        for (const language of ['axiom', 'axiom-interface', 'axiom-assembly', 'axiom-symbol']) {
            assert.ok(extension.packageJSON.contributes.grammars.some((grammar: { language: string }) => grammar.language === language));
        }
        assert.ok(extension.packageJSON.contributes.snippets.some((snippet: { language: string }) => snippet.language === 'axiom'));
        assert.ok(process.env.AXIOM_COMPILER, 'Set AXIOM_COMPILER for the IDE test');
        await vscode.workspace.getConfiguration('axiom').update('compilerPath', process.env.AXIOM_COMPILER, vscode.ConfigurationTarget.Global);
        const root = fs.mkdtempSync(path.join(os.tmpdir(), 'axiom-host-test-'));
        const file = path.join(root, 'editor.ax');
        const uri = vscode.Uri.file(file);
        try {
            for (const [extension, language, content] of [
                ['axasm', 'axiom-assembly', '.axasm 1\n.program 1 8 0 0\n.code\nfunc main:\nRET returns=0'],
                ['symbol', 'axiom-symbol', 'identity|function|_Fidentityii|int|int']
            ]) {
                const artifact = path.join(root, `editor.${extension}`);
                fs.writeFileSync(artifact, content);
                assert.strictEqual((await vscode.workspace.openTextDocument(vscode.Uri.file(artifact))).languageId, language);
            }
            fs.writeFileSync(file, 'func main:int() { return missing; }');
            const document = await vscode.workspace.openTextDocument(uri);
            assert.strictEqual(document.languageId, 'axiom');
            await extension.activate();
            const declarations = path.join(root, '接口.axi');
            const declarationUri = vscode.Uri.file(declarations);
            fs.writeFileSync(declarations, 'func add:int(a:List<int>);');
            const declarationDoc = await vscode.workspace.openTextDocument(declarationUri);
            assert.strictEqual(declarationDoc.languageId, 'axiom-interface');
            const declarationDeadline = Date.now() + 10000;
            while (!vscode.languages.getDiagnostics(declarationUri).length && Date.now() < declarationDeadline) {
                await new Promise(resolve => setTimeout(resolve, 50));
            }
            assert.match(vscode.languages.getDiagnostics(declarationUri)[0]?.message ?? '', /parameters must be/);
            const signatureEdit = new vscode.WorkspaceEdit();
            signatureEdit.replace(declarationUri, new vscode.Range(0, 0, declarationDoc.lineCount, 0), 'func add:int(a:int, b:int);');
            await vscode.workspace.applyEdit(signatureEdit);
            await declarationDoc.save();
            const signatureDeadline = Date.now() + 5000;
            while (vscode.languages.getDiagnostics(declarationUri).length && Date.now() < signatureDeadline) {
                await new Promise(resolve => setTimeout(resolve, 50));
            }
            assert.deepStrictEqual(vscode.languages.getDiagnostics(declarationUri), []);
            const deadline = Date.now() + 15000;
            while (!vscode.languages.getDiagnostics(uri).length && Date.now() < deadline) {
                await new Promise(resolve => setTimeout(resolve, 50));
            }
            const diagnostics = vscode.languages.getDiagnostics(uri);
            assert.strictEqual(diagnostics.length, 1);
            assert.strictEqual(diagnostics[0].source, 'axiomc');
            assert.match(diagnostics[0].message, /missing/);
            const edit = new vscode.WorkspaceEdit();
            edit.replace(uri, new vscode.Range(0, 0, document.lineCount, 0), 'func main:int() { value x:int? = 0; if x.has_value; { return x.value; } return 0; }');
            assert.strictEqual(await vscode.workspace.applyEdit(edit), true);
            await document.save();
            const clearDeadline = Date.now() + 5000;
            while (vscode.languages.getDiagnostics(uri).length && Date.now() < clearDeadline) {
                await new Promise(resolve => setTimeout(resolve, 50));
            }
            assert.deepStrictEqual(vscode.languages.getDiagnostics(uri), []);
            // A real nullable conversion error must publish and clear again after saving.
            const nullableError = new vscode.WorkspaceEdit();
            nullableError.replace(uri, new vscode.Range(0, 0, document.lineCount, 0), 'func main:int() { value x:int? = 42; return x; }');
            await vscode.workspace.applyEdit(nullableError);
            await document.save();
            const nullableDeadline = Date.now() + 5000;
            while (!vscode.languages.getDiagnostics(uri).length && Date.now() < nullableDeadline) {
                await new Promise(resolve => setTimeout(resolve, 50));
            }
            assert.ok(vscode.languages.getDiagnostics(uri).some(d => d.severity === vscode.DiagnosticSeverity.Error));
            const nullableFix = new vscode.WorkspaceEdit();
            nullableFix.replace(uri, new vscode.Range(0, 0, document.lineCount, 0), 'func main:int() { value x:int? = 0; return x.value; }');
            await vscode.workspace.applyEdit(nullableFix);
            await document.save();
            const nullableClearDeadline = Date.now() + 5000;
            while (vscode.languages.getDiagnostics(uri).length && Date.now() < nullableClearDeadline) {
                await new Promise(resolve => setTimeout(resolve, 50));
            }
            assert.deepStrictEqual(vscode.languages.getDiagnostics(uri), []);
            await vscode.window.showTextDocument(document);
            const suggestionSource = 'func main:int(){const result:int?=0x2A; value text:str=$"item={result.ha}";}';
            const suggestionEdit = new vscode.WorkspaceEdit();
            suggestionEdit.replace(uri, new vscode.Range(0, 0, document.lineCount, 0), suggestionSource);
            await vscode.workspace.applyEdit(suggestionEdit);
            assert.ok(document.isDirty, 'Completion must work without saving');
            const suggestions = await vscode.commands.executeCommand<vscode.CompletionList>(
                'vscode.executeCompletionItemProvider', uri, new vscode.Position(0, suggestionSource.indexOf('.ha') + 3), '.');
            assert.ok(suggestions?.items.some(item => item.label === 'has_value' && item.kind === vscode.CompletionItemKind.Property));
            const headerSource = 'func digit:int public ';
            const headerEdit = new vscode.WorkspaceEdit();
            headerEdit.replace(uri, new vscode.Range(0, 0, document.lineCount, 0), headerSource);
            await vscode.workspace.applyEdit(headerEdit);
            const headerSuggestions = await vscode.commands.executeCommand<vscode.CompletionList>(
                'vscode.executeCompletionItemProvider', uri, new vscode.Position(0, headerSource.length));
            for (const label of ['inline', 'static', 'const']) {
                assert.ok(headerSuggestions?.items.some(item => item.label === label && item.detail === 'Function modifier (any order)'));
            }
            const suggestionFix = new vscode.WorkspaceEdit();
            suggestionFix.replace(uri, new vscode.Range(0, 0, document.lineCount, 0), 'func main:int(){value result:int?=0; return result.value;}');
            await vscode.workspace.applyEdit(suggestionFix);
            const oldCompiler = process.env.AXIOM_COMPILER;
            const pathKey = Object.keys(process.env).find(key => key.toUpperCase() === 'PATH') ?? 'PATH';
            const oldPath = process.env[pathKey];
            process.env[pathKey] = path.dirname(oldCompiler!) + path.delimiter + (oldPath ?? '');
            process.env.AXIOM_COMPILER = '';
            await vscode.workspace.getConfiguration('axiom').update('compilerPath', 'axiomc', vscode.ConfigurationTarget.Global);
            const executions: string[] = [];
            const exitCodes: (number | undefined)[] = [];
            const listener = vscode.tasks.onDidEndTaskProcess(event => {
                if (event.execution.task.source === 'Axiom') {
                    executions.push(path.basename((event.execution.task.execution as vscode.ProcessExecution).process));
                    exitCodes.push(event.exitCode);
                }
            });
            try {
                await vscode.commands.executeCommand('axiom.run', uri);
                assert.deepStrictEqual(executions.map(name => name.replace(/\.exe$/, '')), ['axiomc', 'axiom'], JSON.stringify(exitCodes));
                assert.ok(fs.existsSync(path.join(root, 'editor.axbin')));
                executions.length = 0;
                const broken = new vscode.WorkspaceEdit();
                broken.replace(uri, new vscode.Range(0, 0, document.lineCount, 0), 'func main:int() { return missing; }');
                await vscode.workspace.applyEdit(broken);
                await document.save();
                await vscode.commands.executeCommand('axiom.run', uri);
                assert.deepStrictEqual(executions.map(name => name.replace(/\.exe$/, '')), ['axiomc']);
            } finally {
                listener.dispose();
                process.env.AXIOM_COMPILER = oldCompiler;
                process.env[pathKey] = oldPath;
            }
        } finally {
            fs.rmSync(root, { recursive: true, force: true });
        }
    });
});

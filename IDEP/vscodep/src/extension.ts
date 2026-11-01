import * as vscode from 'vscode';
import { LanguageClient, TransportKind } from 'vscode-languageclient/node';
import * as path from 'path';
import { execFile } from 'child_process';

type Step = { command: string; args: string[]; cwd: string };
const { plan } = require('../../server/tools') as {
    plan(action: string, file: string, text: string, settings: object): Step[];
};

async function executeStep(step: Step, action: string, folder: vscode.WorkspaceFolder): Promise<void> {
    const task = new vscode.Task({ type: 'axiom', action }, folder,
        `Axiom: ${path.basename(step.command)}`, 'Axiom',
        new vscode.ProcessExecution(step.command, step.args, { cwd: step.cwd }), '$axiom');
    task.presentationOptions = { reveal: vscode.TaskRevealKind.Always, focus: action === 'run' };
    await new Promise<void>((resolve, reject) => {
        let execution: vscode.TaskExecution | undefined;
        let finished = false;
        const finish = (error?: Error) => {
            if (finished) { return; }
            finished = true;
            listener.dispose();
            endListener.dispose();
            if (error) { reject(error); } else { resolve(); }
        };
        const listener = vscode.tasks.onDidEndTaskProcess(event => {
            if (event.execution !== execution) { return; }
            if (event.exitCode === 0) { finish(); }
            else { finish(new Error(`Axiom task failed or was cancelled (exit ${event.exitCode ?? 'unknown'}). See terminal output.`)); }
        });
        const endListener = vscode.tasks.onDidEndTask(event => {
            if (event.execution === execution) {
                setTimeout(() => finish(new Error('Axiom task ended without a successful process result.')), 0);
            }
        });
        vscode.tasks.executeTask(task).then(value => { execution = value; }, error => {
            finish(error);
        });
    });
}

async function runAction(action: string, uri?: vscode.Uri): Promise<void> {
    try {
        if (!vscode.workspace.isTrusted) { throw new Error('Trust this workspace before running Axiom commands.'); }
        const target = uri ?? vscode.window.activeTextEditor?.document.uri;
        if (!target || target.scheme !== 'file') { throw new Error('Open or select a saved .ax or .axbin file first.'); }
        const folder = vscode.workspace.getWorkspaceFolder(target) ?? vscode.workspace.workspaceFolders?.[0];
        if (!folder) { throw new Error('Open a folder in VS Code before using Axiom compile, run or AOT tasks.'); }
        let text = '';
        if (path.extname(target.fsPath).toLowerCase() === '.ax') {
            const document = await vscode.workspace.openTextDocument(target);
            if (document.isDirty && !await document.save()) { return; }
            text = document.getText();
        }
        const config = vscode.workspace.getConfiguration('axiom', target);
        const steps = plan(action, target.fsPath, text, {
            compilerPath: config.get<string>('compilerPath'),
            runtimePath: config.get<string>('runtimePath'),
            aotPath: config.get<string>('aotPath'),
            libraryPaths: config.get<string[]>('libraryPaths')
        });
        for (const step of steps) {
            await executeStep(step, action, folder);
        }
    } catch (error) {
        console.error('Axiom command failed:', error);
        void vscode.window.showErrorMessage(String(error));
    }
}

let client: LanguageClient | undefined;
async function registerFileTypes(context: vscode.ExtensionContext, action: string): Promise<void> {
    try {
        if (process.platform !== 'win32') { throw new Error('Windows file associations are available on Windows only.'); }
        if (!vscode.workspace.isTrusted) { throw new Error('Trust this workspace before registering file associations.'); }
        const language = vscode.workspace.getConfiguration('axiom').get<string>('fileTypeLanguage', 'Auto');
        const args = ['-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', context.asAbsolutePath('server/file-types.ps1'),
            '-Action', action, '-Language', language, '-IconPath', context.asAbsolutePath('resource/SICON.ico'),
            '-EditorPath', process.execPath, '-Editor', 'VSCode'];
        const output = await new Promise<string>((resolve, reject) => {
            execFile('powershell.exe', args, { windowsHide: true }, (error, stdout, stderr) => {
                if (error) { reject(new Error(stderr || error.message)); } else { resolve(stdout.trim()); }
            });
        });
        void vscode.window.showInformationMessage(output);
    } catch (error) { void vscode.window.showErrorMessage(String(error)); }
}

export async function activate(context: vscode.ExtensionContext): Promise<void> {
    context.subscriptions.push(
        vscode.commands.registerCommand('axiom.registerFileTypes', () => registerFileTypes(context, 'Register')),
        vscode.commands.registerCommand('axiom.restoreFileTypes', () => registerFileTypes(context, 'Restore'))
    );
    for (const action of ['compile', 'run', 'aot']) {
        context.subscriptions.push(vscode.commands.registerCommand(`axiom.${action}`, (uri?: vscode.Uri) => runAction(action, uri)));
    }
    const server = { module: context.asAbsolutePath('server/server.js'), transport: TransportKind.stdio };
    const configuration = vscode.workspace.getConfiguration('axiom');
    client = new LanguageClient('axiom', 'Axiom', server, {
        documentSelector: [{ scheme: 'file', language: 'axiom' }, { scheme: 'file', language: 'axiom-interface' }],
        initializationOptions: {
            compilerPath: configuration.get<string>('compilerPath'),
            libraryPaths: configuration.get<string[]>('libraryPaths')
        },
        synchronize: { configurationSection: 'axiom' }
    });
    context.subscriptions.push(client);
    await client.start();
}
export function deactivate(): Thenable<void> | undefined {
    return client?.stop();
}

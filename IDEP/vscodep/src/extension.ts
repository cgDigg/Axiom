import * as vscode from 'vscode';
import { LanguageClient, TransportKind } from 'vscode-languageclient/node';

let client: LanguageClient | undefined;
export async function activate(context: vscode.ExtensionContext): Promise<void> {
    const server = { module: context.asAbsolutePath('server/server.js'), transport: TransportKind.stdio };
    const configuration = vscode.workspace.getConfiguration('axiom');
    client = new LanguageClient('axiom', 'Axiom', server, {
        documentSelector: [{ scheme: 'file', language: 'axiom' }],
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

import * as fs from 'fs';
import * as vscode from 'vscode';
import { LanguageClient, LanguageClientOptions, ServerOptions } from 'vscode-languageclient/node';

let client: LanguageClient | undefined;

export function activate(context: vscode.ExtensionContext) {
    const output = vscode.window.createOutputChannel('C+ Language');
    context.subscriptions.push(output);

    const serverPath = context.asAbsolutePath('server/oslsp.exe');

    output.appendLine('[ext] activate');
    output.appendLine('[ext] serverPath = ' + serverPath);
    output.appendLine('[ext] server exists = ' + (fs.existsSync(serverPath) ? 'yes' : 'no'));

    const serverOptions: ServerOptions = {
        run: { command: serverPath },
        debug: { command: serverPath }
    };

    const clientOptions: LanguageClientOptions = {
        documentSelector: [
            { scheme: 'file', language: 'cplus' }
        ]
    };

    client = new LanguageClient(
        'cplusLanguageServer',
        'C+ Language Server',
        serverOptions,
        clientOptions
    );

    client.onDidChangeState((e) => {
        output.appendLine('[ext] state: ' + e.oldState + ' -> ' + e.newState);
    });

    client.start();
    output.appendLine('[ext] client.start() called');
}

export function deactivate(): Thenable<void> | undefined {
    if (!client) {
        return undefined;
    }

    return client.stop();
}
import { defineConfig } from '@vscode/test-cli';

export default defineConfig({
	files: 'out/test/**/*.test.js',
	workspaceFolder: '../tests',
	useInstallation: process.env.AXIOM_VSCODE ? { fromPath: process.env.AXIOM_VSCODE } : undefined,
	launchArgs: ['--disable-gpu', '--disable-workspace-trust'],
});

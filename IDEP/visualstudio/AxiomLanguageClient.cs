using System;
using System.Collections.Generic;
using System.ComponentModel.Composition;
using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Threading;
using System.Threading.Tasks;
using Microsoft.VisualStudio.LanguageServer.Client;
using Microsoft.VisualStudio.Threading;
using Microsoft.VisualStudio.Utilities;

namespace Axiom.Editor
{
    public static class ContentTypes
    {
        [Export, Name("axiom"), BaseDefinition(CodeRemoteContentDefinition.CodeRemoteContentTypeName)]
        public static ContentTypeDefinition AxiomContentType = null;

        [Export, FileExtension(".ax"), ContentType("axiom")]
        public static FileExtensionToContentTypeDefinition AxiomExtension = null;

        [Export, Name("axiom-interface"), BaseDefinition(CodeRemoteContentDefinition.CodeRemoteContentTypeName)]
        public static ContentTypeDefinition InterfaceContentType = null;
        [Export, FileExtension(".axi"), ContentType("axiom-interface")]
        public static FileExtensionToContentTypeDefinition InterfaceExtension = null;

        [Export, Name("axiom-assembly"), BaseDefinition("code")]
        public static ContentTypeDefinition AssemblyContentType = null;
        [Export, FileExtension(".axasm"), ContentType("axiom-assembly")]
        public static FileExtensionToContentTypeDefinition AssemblyExtension = null;
        [Export, Name("axiom-symbol"), BaseDefinition("text")]
        public static ContentTypeDefinition SymbolContentType = null;
        [Export, FileExtension(".symbol"), ContentType("axiom-symbol")]
        public static FileExtensionToContentTypeDefinition SymbolExtension = null;
    }

    [ContentType("axiom")]
    [ContentType("axiom-interface")]
    [Export(typeof(ILanguageClient))]
    public sealed class AxiomLanguageClient : ILanguageClient
    {
        public string Name => "Axiom";
        public IEnumerable<string> ConfigurationSections => new[] { "axiom" };
        public object InitializationOptions => null;
        public IEnumerable<string> FilesToWatch => null;
        public bool ShowNotificationOnInitializeFailed => true;
        public event AsyncEventHandler<EventArgs> StartAsync;
        // The host subscribes to this event; the process exits when its input closes.
        public event AsyncEventHandler<EventArgs> StopAsync { add { } remove { } }

        public async Task<Connection> ActivateAsync(CancellationToken token)
        {
            await Task.Yield();
            token.ThrowIfCancellationRequested();
            var root = Path.GetDirectoryName(Assembly.GetExecutingAssembly().Location);
            var info = new ProcessStartInfo
            {
                FileName = Environment.GetEnvironmentVariable("AXIOM_NODE") ?? "node",
                Arguments = "\"" + Path.Combine(root, "server", "server.js") + "\"",
                RedirectStandardInput = true,
                RedirectStandardOutput = true,
                UseShellExecute = false,
                CreateNoWindow = true
            };
            var process = Process.Start(info);
            if (process == null) throw new InvalidOperationException("Cannot start Axiom language server.");
            return new Connection(process.StandardOutput.BaseStream, process.StandardInput.BaseStream);
        }

        public async Task OnLoadedAsync()
        {
            if (StartAsync != null) await StartAsync.InvokeAsync(this, EventArgs.Empty);
        }
        public Task OnServerInitializedAsync() => Task.CompletedTask;
        public Task<InitializationFailureContext> OnServerInitializeFailedAsync(ILanguageClientInitializationInfo info)
            => Task.FromResult(new InitializationFailureContext { FailureMessage = info.StatusMessage });
    }
}

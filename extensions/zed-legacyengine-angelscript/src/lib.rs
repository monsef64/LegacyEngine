use std::{env, fs};
use zed_extension_api::{self as zed, settings::LspSettings, LanguageServerId, Result};

struct AngelScriptExtension;

impl zed::Extension for AngelScriptExtension {
    fn new() -> Self { Self }

    fn language_server_command(
        &mut self,
        _id: &LanguageServerId,
        worktree: &zed::Worktree,
    ) -> Result<zed::Command> {
        // Embed distribution assets in WASM; never depend on a source checkout path.
        fs::write("legacyengine-as-server.cjs", include_str!("../server/server.cjs"))
            .map_err(|error| error.to_string())?;
        fs::write("api.json", include_str!("../server/api.json"))
            .map_err(|error| error.to_string())?;
        let script = env::current_dir().map_err(|error| error.to_string())?
            .join("legacyengine-as-server.cjs").to_string_lossy().into_owned();
        let command = worktree.which("node")
            .ok_or("Node.js 22+ is required for the LegacyEngine AngelScript language server")?;
        Ok(zed::Command {
            command,
            args: vec![script],
            env: worktree.shell_env(),
        })
    }

    fn language_server_initialization_options(
        &mut self,
        _id: &LanguageServerId,
        worktree: &zed::Worktree,
    ) -> Result<Option<zed::serde_json::Value>> {
        Ok(LspSettings::for_worktree("legacyengine-as", worktree)
            .ok().and_then(|settings| settings.initialization_options))
    }
}
zed::register_extension!(AngelScriptExtension);

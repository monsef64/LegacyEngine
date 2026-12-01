-- First enable Project > Discord RPC. Requires a running Discord desktop client.
-- Use your Discord application's ID and uploaded Art Asset image keys.
local reported = false
function onStart()
    DiscordRPC.appId = "1099618430065324082" -- IDs are strings: avoid numeric precision loss
    DiscordRPC.details = "A demo activity by vaporvee"
    DiscordRPC.state = "Checkpoint 23/23"
    DiscordRPC.largeImage = "example_game"
    DiscordRPC.largeImageText = "Try it now!"
    DiscordRPC.smallImage = "boss"
    DiscordRPC.smallImageText = "Fighting the end boss! D:"
    DiscordRPC.startTimestamp = math.floor(Time.getUnixTimeFromSystem())
    -- Optional countdown; set nil (or 0) to omit it:
    -- DiscordRPC.endTimestamp = DiscordRPC.startTimestamp + 3600
    local queued, reason = DiscordRPC.refresh()
    print(queued and "Discord activity queued" or reason)
end
function onUpdate(dt)
    if not reported and DiscordRPC.status == "Connected" then
        reported = true
        Debug.log("Discord Rich Presence connected")
    end
end

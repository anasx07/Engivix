-- Default GameController for Empty Engivix Projects (Zero-C++)

function OnCreate()
    HUD.Message("Welcome", "Engivix Lua Project Ready!", 2.5, 0.3, 0.9, 1.0)
    UI.SetBinding("Game.Status", "Running")
end

function OnUpdate(dt)
    -- Add gameplay logic here
end

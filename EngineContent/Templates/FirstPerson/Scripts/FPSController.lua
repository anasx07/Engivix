-- First Person Shooter Starter Controller (COD-Style, Zero-C++)
-- Controls: WASD Move, LeftShift Sprint, Space Jump, Mouse Look, Left Click Shoot, R Reload

local WALK_SPEED = 6.5
local SPRINT_SPEED = 10.5
local MOUSE_SENSITIVITY = 0.0028
local GRAVITY = -24.0
local JUMP_VELOCITY = 9.0
local EYE_HEIGHT = 1.7
local MAX_AMMO = 30
local FIRE_COOLDOWN = 0.11

local state = {
    yaw = 0.0,
    pitch = 0.0,
    velY = 0.0,
    isGrounded = true,
    ammo = MAX_AMMO,
    score = 0,
    shotsFired = 0,
    cooldownTimer = 0.0,
    tracerId = nil,
    tracerTimer = 0.0
}

local function updateHUD()
    UI.SetBinding("FPS.Ammo", string.format("%d / %d", state.ammo, MAX_AMMO))
    UI.SetBinding("FPS.Score", tostring(state.score))
    UI.SetBinding("FPS.Shots", tostring(state.shotsFired))
    HUD.Message("FPSStatus", string.format("Ammo: %d/%d | Score: %d | Shots: %d", state.ammo, MAX_AMMO, state.score, state.shotsFired), 0.25, 0.95, 0.95, 0.95)
end

local function spawnTracer(hx, hy, hz)
    if state.tracerId and state.tracerId ~= 0 then
        DestroyEntity(state.tracerId)
    end
    local tid = CreateEntity("ShotTracer")
    if tid and tid ~= 0 then
        SetPrimitiveMesh(tid, "Sphere")
        SetMaterialColor(tid, 1.0, 0.7, 0.15, 1.0, 0.0, 0.2)
        SetEntityPosition(tid, hx, hy, hz)
        SetEntityScale(tid, 0.22, 0.22, 0.22)
        state.tracerId = tid
        state.tracerTimer = 0.15
    end
end

local function fireWeapon()
    if state.cooldownTimer > 0.0 then return end
    if state.ammo <= 0 then
        HUD.Message("FPSAlert", "Empty Magazine! Press R to Reload", 1.0, 1.0, 0.35, 0.2)
        return
    end

    state.ammo = state.ammo - 1
    state.shotsFired = state.shotsFired + 1
    state.cooldownTimer = FIRE_COOLDOWN

    local px, py, pz = GetPosition()
    local fx, fy, fz = Camera.GetForward(Entity.id)
    Audio.Play("EngineContent/Sounds/Impact_Metal.wav", 0.55, false)

    local hit = Physics.RaycastIgnoring(px, py, pz, fx, fy, fz, 120.0, Entity.id)
    if hit and hit.hit and hit.position then
        spawnTracer(hit.position.x, hit.position.y, hit.position.z)
        local hitTag = (hit.entityID and hit.entityID ~= 0) and (GetEntityTag(hit.entityID) or "") or ""
        if string.sub(hitTag, 1, 7) == "Target_" then
            state.score = state.score + 100
            if hit.entityID and hit.entityID ~= 0 then
                SetMaterialColor(hit.entityID, 0.2, 0.95, 0.35, 1.0, 0.1, 0.3)
            end
            HUD.Message("FPSHit", string.format("TARGET HIT! +100 (%s)", hitTag), 0.8, 0.25, 1.0, 0.45)
        end
    else
        spawnTracer(px + fx * 18.0, py + fy * 18.0, pz + fz * 18.0)
    end
    updateHUD()
end

function OnCreate()
    local _, ry, _ = GetRotation()
    state.yaw = ry or 0.0
    -- Color targets bright red so they stand out in the range
    for i = 1, 3 do
        local t = FindEntityByTag("Target_" .. tostring(i))
        if t and t ~= 0 then
            SetMaterialColor(t, 0.95, 0.22, 0.2, 1.0, 0.15, 0.4)
        end
    end
    HUD.Message("FPSTip", "FPS Ready! WASD Move, Shift Sprint, LMB Shoot, R Reload", 3.0, 0.3, 0.9, 1.0)
    updateHUD()
end

function OnUpdate(dt)
    if dt <= 0.0 then return end
    if dt > 0.05 then dt = 0.05 end

    if state.cooldownTimer > 0.0 then
        state.cooldownTimer = state.cooldownTimer - dt
    end
    if state.tracerTimer > 0.0 then
        state.tracerTimer = state.tracerTimer - dt
        if state.tracerTimer <= 0.0 and state.tracerId and state.tracerId ~= 0 then
            DestroyEntity(state.tracerId)
            state.tracerId = nil
        end
    end

    -- Mouse look
    local dx, dy = Input.GetMouseDelta()
    if dx ~= 0.0 or dy ~= 0.0 then
        state.yaw = state.yaw - dx * MOUSE_SENSITIVITY
        state.pitch = state.pitch - dy * MOUSE_SENSITIVITY
        if state.pitch > 1.45 then state.pitch = 1.45 end
        if state.pitch < -1.45 then state.pitch = -1.45 end
        SetRotation(state.pitch, state.yaw, 0.0)
    end

    -- Movement along horizontal yaw plane
    local moveForward = 0.0
    local moveRight = 0.0
    if Input.IsKeyPressed(KeyCode.W) then moveForward = moveForward + 1.0 end
    if Input.IsKeyPressed(KeyCode.S) then moveForward = moveForward - 1.0 end
    if Input.IsKeyPressed(KeyCode.D) then moveRight = moveRight + 1.0 end
    if Input.IsKeyPressed(KeyCode.A) then moveRight = moveRight - 1.0 end

    local speed = WALK_SPEED
    if Input.IsKeyPressed(KeyCode.LeftShift) then
        speed = SPRINT_SPEED
    end

    local px, py, pz = GetPosition()
    if moveForward ~= 0.0 or moveRight ~= 0.0 then
        local len = math.sqrt(moveForward * moveForward + moveRight * moveRight)
        moveForward = moveForward / len
        moveRight = moveRight / len

        local sinY = math.sin(state.yaw)
        local cosY = math.cos(state.yaw)
        -- Forward in Engivix right-handed Y-up: (-sin(yaw), 0, -cos(yaw)); Right: (cos(yaw), 0, -sin(yaw))
        local dirX = (-sinY * moveForward) + (cosY * moveRight)
        local dirZ = (-cosY * moveForward) + (-sinY * moveRight)
        px = px + dirX * speed * dt
        pz = pz + dirZ * speed * dt
    end

    -- Jump & gravity
    if Input.IsKeyJustPressed(KeyCode.Space) and state.isGrounded then
        state.velY = JUMP_VELOCITY
        state.isGrounded = false
        Audio.Play("EngineContent/Sounds/Jump.wav", 0.45, false)
    end
    state.velY = state.velY + GRAVITY * dt
    py = py + state.velY * dt
    if py <= EYE_HEIGHT then
        py = EYE_HEIGHT
        state.velY = 0.0
        state.isGrounded = true
    end
    SetPosition(px, py, pz)

    -- Reload
    if Input.IsKeyJustPressed(KeyCode.R) then
        state.ammo = MAX_AMMO
        HUD.Message("FPSReload", "Reloaded!", 0.8, 0.4, 0.9, 1.0)
        updateHUD()
    end

    -- Shoot
    if Input.IsMouseButtonJustPressed(MouseButton.Left) or Input.IsMouseButtonPressed(MouseButton.Left) then
        Input.SetCursorLocked(true)
        fireWeapon()
    end
end

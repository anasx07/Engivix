-- Endless Runner Starter Controller (Subway Surfers Style, Zero-C++)
-- Lanes: -3 (Left), 0 (Center), +3 (Right). Auto-runs toward -Z.

local LANES = { -3.0, 0.0, 3.0 }
local LANE_SPEED = 14.0
local BASE_RUN_SPEED = 12.0
local MAX_RUN_SPEED = 28.0
local GRAVITY = -28.0
local JUMP_VELOCITY = 11.5
local GROUND_Y = 1.0
local TRACK_SEGMENT_LENGTH = 16.0

local state = {
    laneIndex = 2,
    posX = 0.0,
    posY = GROUND_Y,
    posZ = 0.0,
    velY = 0.0,
    isGrounded = true,
    speed = BASE_RUN_SPEED,
    score = 0,
    coins = 0,
    gameOver = false,
    cameraId = nil,
    trackId = nil,
    nextSpawnZ = -18.0,
    obstacles = {},
    collectibles = {},
    rngSeed = 1337
}

local function nextRand()
    state.rngSeed = (state.rngSeed * 1103515245 + 12345) % 2147483648
    return state.rngSeed / 2147483648.0
end

local function spawnSegment(zPos)
    local obsLane = math.floor(nextRand() * 3) + 1
    local obsId = CreateEntity("Obstacle")
    if obsId and obsId ~= 0 then
        SetPrimitiveMesh(obsId, "Cube")
        SetMaterialColor(obsId, 0.92, 0.18, 0.22, 1.0, 0.1, 0.4)
        SetEntityPosition(obsId, LANES[obsLane], 0.9, zPos)
        SetEntityScale(obsId, 1.6, 1.8, 1.4)
        table.insert(state.obstacles, { id = obsId, x = LANES[obsLane], y = 0.9, z = zPos, active = true })
    end

    local coinLane = ((obsLane) % 3) + 1
    local coinId = CreateEntity("Coin")
    if coinId and coinId ~= 0 then
        SetPrimitiveMesh(coinId, "Sphere")
        SetMaterialColor(coinId, 1.0, 0.85, 0.12, 1.0, 0.85, 0.2)
        SetEntityPosition(coinId, LANES[coinLane], 1.2, zPos - 4.0)
        SetEntityScale(coinId, 0.7, 0.7, 0.7)
        table.insert(state.collectibles, { id = coinId, x = LANES[coinLane], y = 1.2, z = zPos - 4.0, active = true })
    end
end

local function updateHUD()
    local distScore = math.floor(-state.posZ)
    state.score = distScore + (state.coins * 10)
    UI.SetBinding("Runner.Score", tostring(state.score))
    UI.SetBinding("Runner.Coins", tostring(state.coins))
    UI.SetBinding("Runner.Speed", string.format("%.1f", state.speed))
    if not state.gameOver then
        HUD.Message("RunnerStatus", string.format("Score: %d | Coins: %d | A/D: Lane | Space: Jump", state.score, state.coins), 0.2, 0.9, 0.95, 1.0)
    end
end

local function resetRun()
    state.laneIndex = 2
    state.posX = 0.0
    state.posY = GROUND_Y
    state.posZ = 0.0
    state.velY = 0.0
    state.isGrounded = true
    state.speed = BASE_RUN_SPEED
    state.score = 0
    state.coins = 0
    state.gameOver = false
    state.nextSpawnZ = -18.0

    for _, o in ipairs(state.obstacles) do
        if o.id then DestroyEntity(o.id) end
    end
    for _, c in ipairs(state.collectibles) do
        if c.id then DestroyEntity(c.id) end
    end
    state.obstacles = {}
    state.collectibles = {}

    SetPosition(state.posX, state.posY, state.posZ)
    for i = 1, 6 do
        spawnSegment(state.nextSpawnZ)
        state.nextSpawnZ = state.nextSpawnZ - TRACK_SEGMENT_LENGTH
    end
    updateHUD()
end

function OnCreate()
    state.cameraId = Camera.GetMain()
    state.trackId = FindEntityByTag("TrackFloor")
    SetMaterialColor(Entity.id, 0.15, 0.85, 0.95, 1.0, 0.2, 0.35)
    resetRun()
    HUD.Message("RunnerTip", "Endless Runner Ready! A/D switch lane, Space jump, R restart", 3.0, 0.3, 1.0, 0.6)
end

function OnUpdate(dt)
    if dt <= 0.0 then return end
    if dt > 0.05 then dt = 0.05 end

    if state.gameOver then
        HUD.Message("RunnerGameOver", string.format("CRASHED! Score: %d - Press R to Restart", state.score), 0.2, 1.0, 0.25, 0.25)
        if Input.IsKeyJustPressed(KeyCode.R) or Input.IsKeyPressed(KeyCode.R) then
            resetRun()
        end
        return
    end

    -- Lane switching
    if (Input.IsKeyJustPressed(KeyCode.A) or Input.IsKeyJustPressed(KeyCode.Left)) and state.laneIndex > 1 then
        state.laneIndex = state.laneIndex - 1
    end
    if (Input.IsKeyJustPressed(KeyCode.D) or Input.IsKeyJustPressed(KeyCode.Right)) and state.laneIndex < 3 then
        state.laneIndex = state.laneIndex + 1
    end

    -- Jump
    if (Input.IsKeyJustPressed(KeyCode.Space) or Input.IsKeyPressed(KeyCode.Space)) and state.isGrounded then
        state.velY = JUMP_VELOCITY
        state.isGrounded = false
        Audio.Play("EngineContent/Sounds/Jump.wav", 0.55, false)
    end

    -- Integrate lane X, vertical Y, forward -Z
    local targetX = LANES[state.laneIndex]
    local diffX = targetX - state.posX
    local stepX = LANE_SPEED * dt
    if math.abs(diffX) <= stepX then
        state.posX = targetX
    elseif diffX > 0 then
        state.posX = state.posX + stepX
    else
        state.posX = state.posX - stepX
    end

    state.velY = state.velY + GRAVITY * dt
    state.posY = state.posY + state.velY * dt
    if state.posY <= GROUND_Y then
        state.posY = GROUND_Y
        state.velY = 0.0
        state.isGrounded = true
    end

    state.speed = math.min(MAX_RUN_SPEED, BASE_RUN_SPEED + (-state.posZ) * 0.04)
    state.posZ = state.posZ - state.speed * dt
    SetPosition(state.posX, state.posY, state.posZ)

    -- Keep ground track under player and follow camera
    if state.trackId and state.trackId ~= 0 then
        SetEntityPosition(state.trackId, 0.0, -0.5, state.posZ - 120.0)
    end
    if state.cameraId and state.cameraId ~= 0 then
        SetEntityPosition(state.cameraId, state.posX * 0.55, state.posY + 3.0, state.posZ + 7.5)
        SetEntityRotation(state.cameraId, -0.28, 0.0, 0.0)
    end

    -- Recycle and spawn segments ahead
    while state.nextSpawnZ > state.posZ - 96.0 do
        spawnSegment(state.nextSpawnZ)
        state.nextSpawnZ = state.nextSpawnZ - TRACK_SEGMENT_LENGTH
    end

    -- Collision checks against obstacles and coins
    for i = #state.obstacles, 1, -1 do
        local o = state.obstacles[i]
        if o.active then
            if math.abs(o.x - state.posX) < 1.1 and math.abs(o.z - state.posZ) < 1.0 and state.posY < 2.2 then
                o.active = false
                state.gameOver = true
                Audio.Play("EngineContent/Sounds/Impact_Metal.wav", 0.7, false)
                break
            elseif o.z > state.posZ + 12.0 then
                DestroyEntity(o.id)
                table.remove(state.obstacles, i)
            end
        end
    end

    for i = #state.collectibles, 1, -1 do
        local c = state.collectibles[i]
        if c.active then
            if math.abs(c.x - state.posX) < 1.2 and math.abs(c.z - state.posZ) < 1.2 and math.abs(c.y - state.posY) < 1.6 then
                c.active = false
                state.coins = state.coins + 1
                DestroyEntity(c.id)
                table.remove(state.collectibles, i)
            elseif c.z > state.posZ + 12.0 then
                DestroyEntity(c.id)
                table.remove(state.collectibles, i)
            end
        end
    end

    updateHUD()
end

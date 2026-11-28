#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include "Shader.h"
#include "Camera.h"

#include <iostream>
#include <vector>
#include <random>
#include <ctime>
#include <sstream>
#include <iomanip>
#include <algorithm>
#include <queue>

const unsigned int SCR_WIDTH = 1280;
const unsigned int SCR_HEIGHT = 720;

const int GRID_SIZE = 13;
const float CELL_SIZE = 4.0f;
const float WALL_HEIGHT = 3.6f;
const float EYE_HEIGHT = 1.7f;

struct Cell {
    int type = 0;            // 0=实心墙, 1=平地, 2=斜坡
    float baseHeight = 0.0f;
    int slopeDir = 0;
    float slopeDelta = 1.6f;
    bool hasLight = false;
    bool hasPillar = false;
    bool visited = false;
};

Cell grid[GRID_SIZE][GRID_SIZE];
std::vector<float> vertices;
std::vector<float> watcherVerts;
std::vector<glm::vec3> lightPositions;

glm::vec3 watcherPos(0.0f);
bool watcherActive = true;
glm::vec3 doorPos(0.0f);
int doorGridX = -1, doorGridZ = -1;

int glitchWallX = -1, glitchWallZ = -1;
bool glitchWallTriggered = false;
bool playerLeftStartArea = false;

Camera camera(glm::vec3(1.5f * CELL_SIZE, EYE_HEIGHT, 1.5f * CELL_SIZE));
float lastX = SCR_WIDTH / 2.0f;
float lastY = SCR_HEIGHT / 2.0f;
bool firstMouse = true;
float deltaTime = 0.0f;
float lastFrame = 0.0f;

bool flashlightOn = true;
bool fKeyPressed = false;
bool fullMapReveal = false;
bool mKeyPressed = false;
float walkBobTimer = 0.0f;

unsigned int VAO, VBO;

void addQuadTo(std::vector<float>& buf, glm::vec3 p0, glm::vec3 p1, glm::vec3 p2, glm::vec3 p3, glm::vec3 normal, float matType, float uScale = 1.0f, float vScale = 1.0f) {
    glm::vec3 pts[6] = { p0, p1, p2, p0, p2, p3 };
    glm::vec2 uvs[6] = {
        {0.0f, 0.0f}, {uScale, 0.0f}, {uScale, vScale},
        {0.0f, 0.0f}, {uScale, vScale}, {0.0f, vScale}
    };
    for (int i = 0; i < 6; ++i) {
        buf.push_back(pts[i].x); buf.push_back(pts[i].y); buf.push_back(pts[i].z);
        buf.push_back(normal.x); buf.push_back(normal.y); buf.push_back(normal.z);
        buf.push_back(uvs[i].x); buf.push_back(uvs[i].y);
        buf.push_back(matType);
    }
}

void addBoxTo(std::vector<float>& buf, glm::vec3 minP, glm::vec3 maxP, float matType) {
    addQuadTo(buf, { minP.x, minP.y, maxP.z }, { maxP.x, minP.y, maxP.z }, { maxP.x, maxP.y, maxP.z }, { minP.x, maxP.y, maxP.z }, { 0, 0, 1 }, matType);
    addQuadTo(buf, { maxP.x, minP.y, minP.z }, { minP.x, minP.y, minP.z }, { minP.x, maxP.y, minP.z }, { maxP.x, maxP.y, minP.z }, { 0, 0, -1 }, matType);
    addQuadTo(buf, { minP.x, minP.y, minP.z }, { minP.x, minP.y, maxP.z }, { minP.x, maxP.y, maxP.z }, { minP.x, maxP.y, minP.z }, { -1, 0, 0 }, matType);
    addQuadTo(buf, { maxP.x, minP.y, maxP.z }, { maxP.x, minP.y, minP.z }, { maxP.x, maxP.y, minP.z }, { maxP.x, maxP.y, maxP.z }, { 1, 0, 0 }, matType);
    addQuadTo(buf, { minP.x, maxP.y, maxP.z }, { maxP.x, maxP.y, maxP.z }, { maxP.x, maxP.y, minP.z }, { minP.x, maxP.y, minP.z }, { 0, 1, 0 }, matType);
}

void addUpsideDownFurniture(std::vector<float>& buf, float cx, float cz, float ceilingY) {
    addBoxTo(buf, { cx - 0.75f, ceilingY - 0.82f, cz - 0.40f }, { cx + 0.75f, ceilingY - 0.74f, cz + 0.40f }, 4.0f);
    float lx[2] = { cx - 0.68f, cx + 0.62f };
    float lz[2] = { cz - 0.34f, cz + 0.28f };
    for (int i = 0; i < 2; ++i)
        for (int j = 0; j < 2; ++j)
            addBoxTo(buf, { lx[i], ceilingY - 0.74f, lz[j] }, { lx[i] + 0.06f, ceilingY, lz[j] + 0.06f }, 4.0f);

    float chairZ = cz + 0.68f;
    addBoxTo(buf, { cx - 0.25f, ceilingY - 0.50f, chairZ - 0.25f }, { cx + 0.25f, ceilingY - 0.44f, chairZ + 0.25f }, 4.0f);
    for (int i = 0; i < 2; ++i)
        for (int j = 0; j < 2; ++j)
            addBoxTo(buf, { cx - 0.22f + i * 0.39f, ceilingY - 0.44f, chairZ - 0.22f + j * 0.39f },
                { cx - 0.17f + i * 0.39f, ceilingY, chairZ - 0.17f + j * 0.39f }, 4.0f);
    addBoxTo(buf, { cx - 0.25f, ceilingY - 0.98f, chairZ + 0.19f }, { cx + 0.25f, ceilingY - 0.50f, chairZ + 0.25f }, 4.0f);
}

// 在死胡同尽头的墙面上，生成带门框、门把手、顶部出口灯牌和门缝微光的真实木门
void addRealisticWallDoor(std::vector<float>& buf, int gx, int gz) {
    float floorY = grid[gx][gz].baseHeight;
    float cx = (gx + 0.5f) * CELL_SIZE;
    float cz = (gz + 0.5f) * CELL_SIZE;

    // 判断死胡同的入口方向，把门贴在正对面的那堵实心墙上
    // dir: 0=贴+Z墙(朝-Z看), 1=贴-Z墙(朝+Z看), 2=贴+X墙(朝-X看), 3=贴-X墙(朝+X看)
    int wallSide = 0;
    if (grid[gx][gz - 1].type != 0) wallSide = 0;      // 入口在 -Z，门贴在 +Z 墙
    else if (grid[gx][gz + 1].type != 0) wallSide = 1; // 入口在 +Z，门贴在 -Z 墙
    else if (grid[gx - 1][gz].type != 0) wallSide = 2; // 入口在 -X，门贴在 +X 墙
    else if (grid[gx + 1][gz].type != 0) wallSide = 3; // 入口在 +X，门贴在 -X 墙

    float doorW = 1.25f;  // 门宽
    float doorH = 2.35f;  // 门高
    float frameT = 0.12f; // 门框厚度

    if (wallSide == 0 || wallSide == 1) {
        float wz = (wallSide == 0) ? ((gz + 1) * CELL_SIZE - 0.04f) : (gz * CELL_SIZE + 0.04f);
        float outDir = (wallSide == 0) ? -1.0f : 1.0f; // 门框向走廊内部凸出的方向
        float zA = std::min(wz, wz + outDir * 0.10f);
        float zB = std::max(wz, wz + outDir * 0.10f);

        // 1. 门板主体（材质 4 = 深色木门，底部留 5cm 门缝）
        addBoxTo(buf, { cx - doorW * 0.5f, floorY + 0.05f, std::min(wz, wz + outDir * 0.06f) },
            { cx + doorW * 0.5f, floorY + doorH, std::max(wz, wz + outDir * 0.06f) }, 4.0f);
        // 2. 立体凸起门框（左柱、右柱、顶部过梁）
        addBoxTo(buf, { cx - doorW * 0.5f - frameT, floorY, zA }, { cx - doorW * 0.5f, floorY + doorH + frameT, zB }, 4.0f);
        addBoxTo(buf, { cx + doorW * 0.5f, floorY, zA }, { cx + doorW * 0.5f + frameT, floorY + doorH + frameT, zB }, 4.0f);
        addBoxTo(buf, { cx - doorW * 0.5f - frameT, floorY + doorH, zA }, { cx + doorW * 0.5f + frameT, floorY + doorH + frameT, zB }, 4.0f);
        // 3. 门把手与锁芯（材质 3 = 金属反光亮色，高度约 1.05m）
        float hzA = std::min(wz + outDir * 0.06f, wz + outDir * 0.14f);
        float hzB = std::max(wz + outDir * 0.06f, wz + outDir * 0.14f);
        addBoxTo(buf, { cx + doorW * 0.36f, floorY + 0.98f, hzA }, { cx + doorW * 0.42f, floorY + 1.15f, hzB }, 3.0f);
        addBoxTo(buf, { cx + doorW * 0.26f, floorY + 1.05f, hzA }, { cx + doorW * 0.42f, floorY + 1.09f, hzB }, 3.0f);
        // 4. 门缝底部渗出的惨白微光（材质 3）
        addBoxTo(buf, { cx - doorW * 0.48f, floorY + 0.004f, std::min(wz, wz + outDir * 0.07f) },
            { cx + doorW * 0.48f, floorY + 0.05f, std::max(wz, wz + outDir * 0.07f) }, 3.0f);
        // 5. 门框上方发光的“EXIT”安全出口灯箱（材质 3）
        addBoxTo(buf, { cx - 0.28f, floorY + doorH + 0.22f, hzA }, { cx + 0.28f, floorY + doorH + 0.42f, hzB }, 3.0f);
    }
    else {
        float wx = (wallSide == 2) ? ((gx + 1) * CELL_SIZE - 0.04f) : (gx * CELL_SIZE + 0.04f);
        float outDir = (wallSide == 2) ? -1.0f : 1.0f;
        float xA = std::min(wx, wx + outDir * 0.10f);
        float xB = std::max(wx, wx + outDir * 0.10f);

        // 1. 门板主体
        addBoxTo(buf, { std::min(wx, wx + outDir * 0.06f), floorY + 0.05f, cz - doorW * 0.5f },
            { std::max(wx, wx + outDir * 0.06f), floorY + doorH, cz + doorW * 0.5f }, 4.0f);
        // 2. 立体凸起门框
        addBoxTo(buf, { xA, floorY, cz - doorW * 0.5f - frameT }, { xB, floorY + doorH + frameT, cz - doorW * 0.5f }, 4.0f);
        addBoxTo(buf, { xA, floorY, cz + doorW * 0.5f }, { xB, floorY + doorH + frameT, cz + doorW * 0.5f + frameT }, 4.0f);
        addBoxTo(buf, { xA, floorY + doorH, cz - doorW * 0.5f - frameT }, { xB, floorY + doorH + frameT, cz + doorW * 0.5f + frameT }, 4.0f);
        // 3. 门把手
        float hxA = std::min(wx + outDir * 0.06f, wx + outDir * 0.14f);
        float hxB = std::max(wx + outDir * 0.06f, wx + outDir * 0.14f);
        addBoxTo(buf, { hxA, floorY + 0.98f, cz + doorW * 0.36f }, { hxB, floorY + 1.15f, cz + doorW * 0.42f }, 3.0f);
        addBoxTo(buf, { hxA, floorY + 1.05f, cz + doorW * 0.26f }, { hxB, floorY + 1.09f, cz + doorW * 0.42f }, 3.0f);
        // 4. 门缝底部微光
        addBoxTo(buf, { std::min(wx, wx + outDir * 0.07f), floorY + 0.004f, cz - doorW * 0.48f },
            { std::max(wx, wx + outDir * 0.07f), floorY + 0.05f, cz + doorW * 0.48f }, 3.0f);
        // 5. 门上方安全出口灯箱
        addBoxTo(buf, { hxA, floorY + doorH + 0.22f, cz - 0.28f }, { hxB, floorY + doorH + 0.42f, cz + 0.28f }, 3.0f);
    }
}

float getFloorHeightAt(float x, float z) {
    int gx = (int)floor(x / CELL_SIZE);
    int gz = (int)floor(z / CELL_SIZE);
    if (gx < 0 || gx >= GRID_SIZE || gz < 0 || gz >= GRID_SIZE) return 0.0f;
    const Cell& c = grid[gx][gz];
    if (c.type == 1) return c.baseHeight;
    if (c.type == 2) {
        float lx = (x - gx * CELL_SIZE) / CELL_SIZE;
        float lz = (z - gz * CELL_SIZE) / CELL_SIZE;
        if (c.slopeDir == 1) return c.baseHeight + lx * c.slopeDelta;
        if (c.slopeDir == 2) return c.baseHeight + (1.0f - lx) * c.slopeDelta;
        if (c.slopeDir == 3) return c.baseHeight + lz * c.slopeDelta;
        if (c.slopeDir == 4) return c.baseHeight + (1.0f - lz) * c.slopeDelta;
    }
    return c.baseHeight;
}

void carveMazeDFS(int cx, int cz, std::mt19937& rng) {
    grid[cx][cz].type = 1;
    int dirs[4][2] = { {2, 0}, {-2, 0}, {0, 2}, {0, -2} };
    std::shuffle(std::begin(dirs), std::end(dirs), rng);

    for (auto& d : dirs) {
        int nx = cx + d[0];
        int nz = cz + d[1];
        if (nx > 0 && nx < GRID_SIZE - 1 && nz > 0 && nz < GRID_SIZE - 1 && grid[nx][nz].type == 0) {
            grid[cx + d[0] / 2][cz + d[1] / 2].type = 1;
            carveMazeDFS(nx, nz, rng);
        }
    }
}

void rebuildSceneGeometry() {
    vertices.clear();
    for (int x = 0; x < GRID_SIZE; ++x) {
        for (int z = 0; z < GRID_SIZE; ++z) {
            const Cell& c = grid[x][z];
            if (c.type == 0) continue;

            float x0 = x * CELL_SIZE, x1 = (x + 1) * CELL_SIZE;
            float z0 = z * CELL_SIZE, z1 = (z + 1) * CELL_SIZE;

            float h00 = c.baseHeight, h10 = c.baseHeight, h11 = c.baseHeight, h01 = c.baseHeight;
            if (c.type == 2) {
                if (c.slopeDir == 1) { h10 += c.slopeDelta; h11 += c.slopeDelta; }
                if (c.slopeDir == 2) { h00 += c.slopeDelta; h01 += c.slopeDelta; }
                if (c.slopeDir == 3) { h01 += c.slopeDelta; h11 += c.slopeDelta; }
                if (c.slopeDir == 4) { h00 += c.slopeDelta; h10 += c.slopeDelta; }
            }

            glm::vec3 f0(x0, h00, z0), f1(x1, h10, z0), f2(x1, h11, z1), f3(x0, h01, z1);
            glm::vec3 fNorm = glm::normalize(glm::cross(f2 - f0, f1 - f0));
            if (fNorm.y < 0) fNorm = -fNorm;
            addQuadTo(vertices, f0, f3, f2, f1, fNorm, 0.0f);

            addQuadTo(vertices, { x0, h00 + WALL_HEIGHT, z0 }, { x1, h10 + WALL_HEIGHT, z0 }, { x1, h11 + WALL_HEIGHT, z1 }, { x0, h01 + WALL_HEIGHT, z1 }, { 0, -1, 0 }, 2.0f);

            if (c.hasLight) {
                float cx = (x0 + x1) * 0.5f, cz = (z0 + z1) * 0.5f;
                float ly = c.baseHeight + WALL_HEIGHT - 0.02f;
                addQuadTo(vertices, { cx - 0.85f, ly, cz - 0.25f }, { cx + 0.85f, ly, cz - 0.25f }, { cx + 0.85f, ly, cz + 0.25f }, { cx - 0.85f, ly, cz + 0.25f }, { 0, -1, 0 }, 3.0f);
            }

            if (c.hasPillar) {
                float cx = (x0 + x1) * 0.5f, cz = (z0 + z1) * 0.5f;
                addBoxTo(vertices, { cx - 0.42f, c.baseHeight, cz - 0.42f }, { cx + 0.42f, c.baseHeight + WALL_HEIGHT, cz + 0.42f }, 1.0f);
            }

            float maxC = std::max({ h00, h10, h11, h01 }) + WALL_HEIGHT + 2.0f;
            float minF = std::min({ h00, h10, h11, h01 }) - 2.0f;
            if (x == 0 || grid[x - 1][z].type == 0)
                addQuadTo(vertices, { x0, minF, z0 }, { x0, minF, z1 }, { x0, maxC, z1 }, { x0, maxC, z0 }, { 1, 0, 0 }, 1.0f);
            if (x == GRID_SIZE - 1 || grid[x + 1][z].type == 0)
                addQuadTo(vertices, { x1, minF, z1 }, { x1, minF, z0 }, { x1, maxC, z0 }, { x1, maxC, z1 }, { -1, 0, 0 }, 1.0f);
            if (z == 0 || grid[x][z - 1].type == 0)
                addQuadTo(vertices, { x1, minF, z0 }, { x0, minF, z0 }, { x0, maxC, z0 }, { x1, maxC, z0 }, { 0, 0, 1 }, 1.0f);
            if (z == GRID_SIZE - 1 || grid[x][z + 1].type == 0)
                addQuadTo(vertices, { x0, minF, z1 }, { x1, minF, z1 }, { x1, maxC, z1 }, { x0, maxC, z1 }, { 0, 0, -1 }, 1.0f);
        }
    }

    int placedCount = 0;
    for (int x = 1; x < GRID_SIZE - 1 && placedCount < 2; ++x) {
        for (int z = 1; z < GRID_SIZE - 1 && placedCount < 2; ++z) {
            if (grid[x][z].type == 1 && !grid[x][z].hasPillar && !grid[x][z].hasLight && (x + z >= 3)) {
                addUpsideDownFurniture(vertices, (x + 0.5f) * CELL_SIZE, (z + 0.5f) * CELL_SIZE, grid[x][z].baseHeight + WALL_HEIGHT);
                placedCount++;
            }
        }
    }

    // 生成贴在死胡同尽头墙面上的真实立体木门（带门框、门把手和出口灯箱）
    if (doorGridX != -1 && doorGridZ != -1) {
        addRealisticWallDoor(vertices, doorGridX, doorGridZ);
    }
}

void generateRandomBackrooms() {
    std::mt19937 rng((unsigned int)time(nullptr));
    for (int x = 0; x < GRID_SIZE; ++x)
        for (int z = 0; z < GRID_SIZE; ++z)
            grid[x][z] = Cell();

    carveMazeDFS(1, 1, rng);

    int loops = 0;
    for (int attempt = 0; attempt < 80 && loops < 4; ++attempt) {
        int rx = 2 + (rng() % (GRID_SIZE - 4));
        int rz = 2 + (rng() % (GRID_SIZE - 4));
        if (grid[rx][rz].type == 0) {
            bool hBridge = (grid[rx - 1][rz].type == 1 && grid[rx + 1][rz].type == 1 && grid[rx][rz - 1].type == 0 && grid[rx][rz + 1].type == 0);
            bool vBridge = (grid[rx][rz - 1].type == 1 && grid[rx][rz + 1].type == 1 && grid[rx - 1][rz].type == 0 && grid[rx + 1][rz].type == 0);
            if (hBridge || vBridge) {
                grid[rx][rz].type = 1;
                loops++;
            }
        }
    }

    int slopesCreated = 0;
    float slopeHeights[2] = { 1.6f, -1.6f };
    for (int x = 2; x < GRID_SIZE - 2 && slopesCreated < 2; ++x) {
        for (int z = 2; z < GRID_SIZE - 2 && slopesCreated < 2; ++z) {
            if (grid[x][z].type != 1 || grid[x][z].baseHeight != 0.0f) continue;
            bool isH = (grid[x - 1][z].type == 1 && grid[x + 1][z].type == 1 && grid[x][z - 1].type == 0 && grid[x][z + 1].type == 0);
            bool isV = (grid[x][z - 1].type == 1 && grid[x][z + 1].type == 1 && grid[x - 1][z].type == 0 && grid[x + 1][z].type == 0);
            if (!isH && !isV) continue;

            grid[x][z].type = 0;
            bool vis[GRID_SIZE][GRID_SIZE] = { false };
            std::queue<std::pair<int, int>> q;
            q.push({ 1, 1 });
            vis[1][1] = true;
            while (!q.empty()) {
                auto [ux, uz] = q.front(); q.pop();
                int d4[4][2] = { {1,0},{-1,0},{0,1},{0,-1} };
                for (auto& d : d4) {
                    int vx = ux + d[0], vz = uz + d[1];
                    if (vx >= 0 && vx < GRID_SIZE && vz >= 0 && vz < GRID_SIZE && !vis[vx][vz] && grid[vx][vz].type != 0) {
                        vis[vx][vz] = true;
                        q.push({ vx, vz });
                    }
                }
            }
            grid[x][z].type = 1;

            std::vector<std::pair<int, int>> isolatedCells;
            for (int ix = 1; ix < GRID_SIZE - 1; ++ix)
                for (int iz = 1; iz < GRID_SIZE - 1; ++iz)
                    if (grid[ix][iz].type != 0 && !vis[ix][iz] && !(ix == x && iz == z))
                        isolatedCells.push_back({ ix, iz });

            if (isolatedCells.size() >= 2 && isolatedCells.size() <= 16) {
                float targetH = slopeHeights[slopesCreated];
                bool clean = true;
                for (auto& p : isolatedCells) if (grid[p.first][p.second].baseHeight != 0.0f) clean = false;
                if (!clean) continue;

                for (auto& p : isolatedCells) grid[p.first][p.second].baseHeight = targetH;
                grid[x][z].type = 2;
                grid[x][z].baseHeight = std::min(0.0f, targetH);
                grid[x][z].slopeDelta = fabs(targetH);

                if (isH) {
                    bool rightIsTarget = !vis[x + 1][z];
                    grid[x][z].slopeDir = (targetH > 0) ? (rightIsTarget ? 1 : 2) : (rightIsTarget ? 2 : 1);
                }
                else {
                    bool downIsTarget = !vis[x][z + 1];
                    grid[x][z].slopeDir = (targetH > 0) ? (downIsTarget ? 3 : 4) : (downIsTarget ? 4 : 3);
                }
                slopesCreated++;
            }
        }
    }

    for (int x = 2; x < GRID_SIZE - 2; ++x) {
        for (int z = 2; z < GRID_SIZE - 2; ++z) {
            if (grid[x][z].type == 1 && grid[x][z].baseHeight == 0.0f && (x + z == 6)) {
                glitchWallX = x;
                glitchWallZ = z;
                break;
            }
        }
        if (glitchWallX != -1) break;
    }

    std::vector<std::pair<int, int>> deadEnds;
    for (int x = 1; x < GRID_SIZE - 1; ++x) {
        for (int z = 1; z < GRID_SIZE - 1; ++z) {
            if (grid[x][z].type != 1 || (x == 1 && z == 1)) continue;
            int openNeighbors = (grid[x + 1][z].type != 0) + (grid[x - 1][z].type != 0) + (grid[x][z + 1].type != 0) + (grid[x][z - 1].type != 0);
            if (openNeighbors == 1) deadEnds.push_back({ x, z });
            else if (openNeighbors >= 3 && (rng() % 3 == 0)) grid[x][z].hasPillar = true;
        }
    }
    std::shuffle(deadEnds.begin(), deadEnds.end(), rng);

    if (!deadEnds.empty()) {
        doorGridX = deadEnds[0].first;
        doorGridZ = deadEnds[0].second;
        doorPos = glm::vec3((doorGridX + 0.5f) * CELL_SIZE, grid[doorGridX][doorGridZ].baseHeight, (doorGridZ + 0.5f) * CELL_SIZE);
    }
    if (deadEnds.size() >= 2) {
        auto [wx, wz] = deadEnds[1];
        watcherPos = glm::vec3((wx + 0.5f) * CELL_SIZE, grid[wx][wz].baseHeight, (wz + 0.5f) * CELL_SIZE);
        watcherActive = true;
    }

    lightPositions.clear();
    for (int x = 1; x < GRID_SIZE - 1; ++x) {
        for (int z = 1; z < GRID_SIZE - 1; ++z) {
            if (grid[x][z].type == 1 && !grid[x][z].hasPillar && ((x * 3 + z * 5) % 6 == 0 || (x == 1 && z == 1))) {
                if (lightPositions.size() < 16) {
                    grid[x][z].hasLight = true;
                    lightPositions.push_back(glm::vec3((x + 0.5f) * CELL_SIZE, grid[x][z].baseHeight + WALL_HEIGHT - 0.25f, (z + 0.5f) * CELL_SIZE));
                }
            }
        }
    }

    rebuildSceneGeometry();

    watcherVerts.clear();
    addBoxTo(watcherVerts, { watcherPos.x - 0.22f, watcherPos.y, watcherPos.z - 0.15f }, { watcherPos.x + 0.22f, watcherPos.y + 2.15f, watcherPos.z + 0.15f }, 4.0f);
}

bool isWalkable(float x, float z) {
    float r = 0.45f;
    float checkPts[4][2] = { {x - r, z - r}, {x + r, z - r}, {x - r, z + r}, {x + r, z + r} };
    for (int i = 0; i < 4; ++i) {
        int gx = (int)floor(checkPts[i][0] / CELL_SIZE);
        int gz = (int)floor(checkPts[i][1] / CELL_SIZE);
        if (gx < 0 || gx >= GRID_SIZE || gz < 0 || gz >= GRID_SIZE) return false;
        if (grid[gx][gz].type == 0) return false;
        if (grid[gx][gz].hasPillar) {
            float cx = (gx + 0.5f) * CELL_SIZE, cz = (gz + 0.5f) * CELL_SIZE;
            if (fabs(x - cx) < 0.82f && fabs(z - cz) < 0.82f) return false;
        }
    }
    return true;
}

void processInput(GLFWwindow* window) {
    if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS)
        glfwSetWindowShouldClose(window, true);

    if (glfwGetKey(window, GLFW_KEY_F) == GLFW_PRESS) {
        if (!fKeyPressed) { flashlightOn = !flashlightOn; fKeyPressed = true; }
    }
    else fKeyPressed = false;

    if (glfwGetKey(window, GLFW_KEY_M) == GLFW_PRESS) {
        if (!mKeyPressed) { fullMapReveal = !fullMapReveal; mKeyPressed = true; }
    }
    else mKeyPressed = false;

    float speed = 4.4f * deltaTime;
    glm::vec3 frontXZ(camera.Front.x, 0.0f, camera.Front.z);
    glm::vec3 rightXZ(camera.Right.x, 0.0f, camera.Right.z);
    glm::vec3 flatFront = glm::length(frontXZ) > 0.001f ? glm::normalize(frontXZ) : glm::vec3(0.0f, 0.0f, -1.0f);
    glm::vec3 flatRight = glm::length(rightXZ) > 0.001f ? glm::normalize(rightXZ) : glm::vec3(1.0f, 0.0f, 0.0f);
    glm::vec3 moveDir(0.0f);

    if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS || glfwGetKey(window, GLFW_KEY_UP) == GLFW_PRESS) moveDir += flatFront;
    if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS || glfwGetKey(window, GLFW_KEY_DOWN) == GLFW_PRESS) moveDir -= flatFront;
    if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS || glfwGetKey(window, GLFW_KEY_LEFT) == GLFW_PRESS) moveDir -= flatRight;
    if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS || glfwGetKey(window, GLFW_KEY_RIGHT) == GLFW_PRESS) moveDir += flatRight;

    bool isMoving = false;
    if (glm::length(moveDir) > 0.001f) {
        isMoving = true;
        moveDir = glm::normalize(moveDir) * speed;
        if (isWalkable(camera.Position.x + moveDir.x, camera.Position.z)) camera.Position.x += moveDir.x;
        if (isWalkable(camera.Position.x, camera.Position.z + moveDir.z)) camera.Position.z += moveDir.z;
    }

    int pgx = (int)floor(camera.Position.x / CELL_SIZE);
    int pgz = (int)floor(camera.Position.z / CELL_SIZE);
    for (int dx = -1; dx <= 1; ++dx) {
        for (int dz = -1; dz <= 1; ++dz) {
            int nx = pgx + dx, nz = pgz + dz;
            if (nx >= 0 && nx < GRID_SIZE && nz >= 0 && nz < GRID_SIZE) grid[nx][nz].visited = true;
        }
    }

    if (!glitchWallTriggered && glitchWallX != -1) {
        if (pgx + pgz >= 11) playerLeftStartArea = true;
        if (playerLeftStartArea && (pgx != glitchWallX || pgz != glitchWallZ)) {
            glm::vec3 gCenter((glitchWallX + 0.5f) * CELL_SIZE, EYE_HEIGHT, (glitchWallZ + 0.5f) * CELL_SIZE);
            glm::vec3 toGlitch = gCenter - camera.Position;
            if (glm::length(toGlitch) > 10.0f && glm::dot(glm::normalize(toGlitch), glm::normalize(camera.Front)) < -0.2f) {
                grid[glitchWallX][glitchWallZ].type = 0;
                rebuildSceneGeometry();
                glBindBuffer(GL_ARRAY_BUFFER, VBO);
                glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(float), vertices.data(), GL_STATIC_DRAW);
                glitchWallTriggered = true;
            }
        }
    }

    float bobOffset = 0.0f;
    if (isMoving) {
        walkBobTimer += deltaTime * 9.5f;
        bobOffset = sin(walkBobTimer) * 0.035f;
    }
    else walkBobTimer = 0.0f;

    float targetY = getFloorHeightAt(camera.Position.x, camera.Position.z) + EYE_HEIGHT + bobOffset;
    camera.Position.y = glm::mix(camera.Position.y, targetY, 0.25f);

    if (watcherActive) {
        glm::vec3 toWatcher = watcherPos + glm::vec3(0, 1.2f, 0) - camera.Position;
        if (glm::length(toWatcher) < 8.0f && glm::dot(glm::normalize(toWatcher), glm::normalize(camera.Front)) > 0.85f) {
            watcherActive = false;
        }
    }
}

void mouse_callback(GLFWwindow* window, double xposIn, double yposIn) {
    float xpos = static_cast<float>(xposIn);
    float ypos = static_cast<float>(yposIn);
    if (firstMouse) { lastX = xpos; lastY = ypos; firstMouse = false; }
    float xoffset = xpos - lastX;
    float yoffset = lastY - ypos;
    lastX = xpos; lastY = ypos;
    camera.ProcessMouseMovement(xoffset, yoffset);
}

void renderMinimap(Shader& minimapShader, unsigned int mapVAO, unsigned int mapVBO) {
    std::vector<float> mapData;
    auto pushRect = [&](float x0, float y0, float x1, float y1, glm::vec3 col) {
        float pts[6][2] = { {x0, y0}, {x1, y0}, {x1, y1}, {x0, y0}, {x1, y1}, {x0, y1} };
        for (int i = 0; i < 6; ++i) {
            mapData.push_back(pts[i][0]); mapData.push_back(pts[i][1]);
            mapData.push_back(col.r); mapData.push_back(col.g); mapData.push_back(col.b);
        }
        };

    pushRect(-1.0f, -1.0f, 1.0f, 1.0f, { 0.05f, 0.05f, 0.04f });

    float step = 2.0f / GRID_SIZE;
    for (int x = 0; x < GRID_SIZE; ++x) {
        for (int z = 0; z < GRID_SIZE; ++z) {
            if (grid[x][z].type == 0) continue;
            if (!fullMapReveal && !grid[x][z].visited) continue;

            float nx0 = -1.0f + x * step + 0.008f;
            float nx1 = -1.0f + (x + 1) * step - 0.008f;
            float ny1 = 1.0f - z * step - 0.008f;
            float ny0 = 1.0f - (z + 1) * step + 0.008f;

            glm::vec3 cellCol(0.55f, 0.48f, 0.28f);
            if (grid[x][z].type == 2) cellCol = glm::vec3(0.35f, 0.65f, 0.78f);
            else if (grid[x][z].baseHeight > 0.5f) cellCol = glm::vec3(0.82f, 0.74f, 0.40f);
            else if (grid[x][z].baseHeight < -0.5f) cellCol = glm::vec3(0.45f, 0.32f, 0.48f);

            pushRect(nx0, ny0, nx1, ny1, cellCol);
        }
    }

    if (fullMapReveal) {
        if (doorPos.x > 0.1f) {
            float dx = -1.0f + (doorPos.x / (GRID_SIZE * CELL_SIZE)) * 2.0f;
            float dy = 1.0f - (doorPos.z / (GRID_SIZE * CELL_SIZE)) * 2.0f;
            pushRect(dx - 0.025f, dy - 0.025f, dx + 0.025f, dy + 0.025f, { 0.2f, 0.95f, 0.95f });
        }
        if (!glitchWallTriggered && glitchWallX != -1) {
            float gx = -1.0f + ((glitchWallX + 0.5f) / GRID_SIZE) * 2.0f;
            float gy = 1.0f - ((glitchWallZ + 0.5f) / GRID_SIZE) * 2.0f;
            pushRect(gx - 0.025f, gy - 0.025f, gx + 0.025f, gy + 0.025f, { 1.0f, 0.55f, 0.0f });
        }
    }

    float px = -1.0f + (camera.Position.x / (GRID_SIZE * CELL_SIZE)) * 2.0f;
    float py = 1.0f - (camera.Position.z / (GRID_SIZE * CELL_SIZE)) * 2.0f;
    pushRect(px - 0.032f, py - 0.032f, px + 0.032f, py + 0.032f, { 0.95f, 0.20f, 0.20f });

    glm::vec2 dir(camera.Front.x, -camera.Front.z);
    if (glm::length(dir) > 0.001f) dir = glm::normalize(dir) * 0.065f;
    pushRect(px + dir.x - 0.018f, py + dir.y - 0.018f, px + dir.x + 0.018f, py + dir.y + 0.018f, { 1.0f, 1.0f, 1.0f });

    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    int mapSize = 220;
    glViewport(SCR_WIDTH - mapSize - 16, SCR_HEIGHT - mapSize - 16, mapSize, mapSize);

    minimapShader.use();
    glBindVertexArray(mapVAO);
    glBindBuffer(GL_ARRAY_BUFFER, mapVBO);
    glBufferData(GL_ARRAY_BUFFER, mapData.size() * sizeof(float), mapData.data(), GL_DYNAMIC_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)(mapData.size() / 5));

    glViewport(0, 0, SCR_WIDTH, SCR_HEIGHT);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
}

int main() {
    glfwInit();
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    GLFWwindow* window = glfwCreateWindow(SCR_WIDTH, SCR_HEIGHT, "Backrooms Level 0", NULL, NULL);
    glfwMakeContextCurrent(window);
    glfwSetCursorPosCallback(window, mouse_callback);
    glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);

    gladLoadGLLoader((GLADloadproc)glfwGetProcAddress);
    glEnable(GL_DEPTH_TEST);

    generateRandomBackrooms();

    glGenVertexArrays(1, &VAO);
    glGenBuffers(1, &VBO);
    glBindVertexArray(VAO);
    glBindBuffer(GL_ARRAY_BUFFER, VBO);
    glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(float), vertices.data(), GL_DYNAMIC_DRAW);
    int stride = 9 * sizeof(float);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, (void*)0); glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, (void*)(3 * sizeof(float))); glEnableVertexAttribArray(1);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride, (void*)(6 * sizeof(float))); glEnableVertexAttribArray(2);
    glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, stride, (void*)(8 * sizeof(float))); glEnableVertexAttribArray(3);

    unsigned int wVAO, wVBO;
    glGenVertexArrays(1, &wVAO);
    glGenBuffers(1, &wVBO);
    glBindVertexArray(wVAO);
    glBindBuffer(GL_ARRAY_BUFFER, wVBO);
    glBufferData(GL_ARRAY_BUFFER, watcherVerts.size() * sizeof(float), watcherVerts.data(), GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, (void*)0); glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, (void*)(3 * sizeof(float))); glEnableVertexAttribArray(1);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride, (void*)(6 * sizeof(float))); glEnableVertexAttribArray(2);
    glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, stride, (void*)(8 * sizeof(float))); glEnableVertexAttribArray(3);

    unsigned int mapVAO, mapVBO;
    glGenVertexArrays(1, &mapVAO);
    glGenBuffers(1, &mapVBO);
    glBindVertexArray(mapVAO);
    glBindBuffer(GL_ARRAY_BUFFER, mapVBO);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void*)0); glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void*)(2 * sizeof(float))); glEnableVertexAttribArray(1);

    Shader sceneShader("scene.vert", "scene.frag");
    Shader minimapShader("minimap.vert", "minimap.frag");

    float titleTimer = 0.0f;
    int frameCount = 0;

    while (!glfwWindowShouldClose(window)) {
        float currentFrame = static_cast<float>(glfwGetTime());
        deltaTime = currentFrame - lastFrame;
        lastFrame = currentFrame;

        titleTimer += deltaTime;
        frameCount++;
        if (titleTimer >= 0.25f) {
            int fps = (int)(frameCount / titleTimer);
            std::ostringstream oss;
            oss << "Backrooms | FPS: " << fps
                << " | Pos: (" << std::fixed << std::setprecision(1)
                << camera.Position.x << ", " << camera.Position.y << ", " << camera.Position.z
                << ") | [F]Light: " << (flashlightOn ? "ON" : "OFF")
                << " | [M]Map: " << (fullMapReveal ? "FULL" : "FOG");
            glfwSetWindowTitle(window, oss.str().c_str());
            titleTimer = 0.0f;
            frameCount = 0;
        }

        processInput(window);

        glClearColor(0.36f, 0.07f, 0.07f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        sceneShader.use();
        glm::mat4 projection = glm::perspective(glm::radians(camera.Zoom), (float)SCR_WIDTH / (float)SCR_HEIGHT, 0.1f, 100.0f);
        glm::mat4 view = camera.GetViewMatrix();
        glm::mat4 model = glm::mat4(1.0f);
        sceneShader.setMat4("projection", projection);
        sceneShader.setMat4("view", view);
        sceneShader.setMat4("model", model);
        sceneShader.setVec3("viewPos", camera.Position);
        sceneShader.setVec3("viewFront", camera.Front);
        sceneShader.setBool("flashlightOn", flashlightOn);
        sceneShader.setFloat("time", currentFrame);

        sceneShader.setInt("numLights", (int)lightPositions.size());
        sceneShader.setInt("flickerIndex", lightPositions.size() > 3 ? 3 : 0);
        for (size_t i = 0; i < lightPositions.size(); ++i) {
            sceneShader.setVec3("lightPositions[" + std::to_string(i) + "]", lightPositions[i]);
        }

        glBindVertexArray(VAO);
        glDrawArrays(GL_TRIANGLES, 0, (GLsizei)(vertices.size() / 9));

        if (watcherActive) {
            glBindVertexArray(wVAO);
            glDrawArrays(GL_TRIANGLES, 0, (GLsizei)(watcherVerts.size() / 9));
        }

        renderMinimap(minimapShader, mapVAO, mapVBO);

        glfwSwapBuffers(window);
        glfwPollEvents();
    }

    glDeleteVertexArrays(1, &VAO); glDeleteBuffers(1, &VBO);
    glDeleteVertexArrays(1, &wVAO); glDeleteBuffers(1, &wVBO);
    glDeleteVertexArrays(1, &mapVAO); glDeleteBuffers(1, &mapVBO);
    glfwTerminate();
    return 0;
}
#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>

#ifndef ASSET_DIR
#define ASSET_DIR "assets"
#endif

int gWidth = 800, gHeight = 600;

glm::vec3 camPos(0.0f, 0.0f, 3.0f);
glm::vec3 camFront(0.0f, 0.0f, -1.0f);
glm::vec3 camUp(0.0f, 1.0f, 0.0f);

float yaw = -90.0f;
float pitch = 0.0f;
float lastX = 400.0f;
float lastY = 300.0f;
float fov = 45.0f;

bool firstMouse = true;
bool invertY = false;
bool wireframe = false;

// 13-апта параметрлері мен тапсырма режимдері
float ambientStrength = 0.1f;
bool orbitLight = false;
bool noMaxClamp = false;
int normalMode = 0;      // 0: transpose(inverse(mat3(model))), 1: mat3(model), 2: no scale
bool gouraudMode = false;  // false: fragment shading, true: vertex (Gouraud) shading
bool showLamp = true;
bool directionalLight = false;
bool colorCycleLight = false;
bool dualLight = false;

const char* phongVertexSrc = R"(#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec2 aTexCoord;
layout (location = 2) in vec3 aNormal;

out vec3 FragPos;
out vec3 Normal;
out vec2 vTexCoord;

uniform mat4 model;
uniform mat4 view;
uniform mat4 projection;
uniform mat3 normalMatrix;

void main() {
    FragPos = vec3(model * vec4(aPos, 1.0));
    Normal = normalMatrix * aNormal;
    vTexCoord = aTexCoord;
    gl_Position = projection * view * vec4(FragPos, 1.0);
}
)";

const char* phongFragmentSrc = R"(#version 330 core
in vec3 FragPos;
in vec3 Normal;
in vec2 vTexCoord;
out vec4 FragColor;

uniform sampler2D ourTexture;
uniform vec3 lightPos;
uniform vec3 lightColor;
uniform float ambientStrength;
uniform int noMaxClamp;
uniform int directionalLight;
uniform vec3 lightDirection;
uniform int dualLight;
uniform vec3 lightPos2;
uniform vec3 lightColor2;

vec3 calcDiffuse(vec3 norm, vec3 lPos, vec3 lColor) {
    vec3 lightDir = (directionalLight != 0)
        ? normalize(-lightDirection)
        : normalize(lPos - FragPos);
    float diffDot = dot(norm, lightDir);
    float diff = (noMaxClamp != 0) ? diffDot : max(diffDot, 0.0);
    return diff * lColor;
}

void main() {
    vec3 norm = normalize(Normal);
    vec3 ambient = ambientStrength * lightColor;
    vec3 diffuse = calcDiffuse(norm, lightPos, lightColor);
    if (dualLight != 0) {
        diffuse += calcDiffuse(norm, lightPos2, lightColor2);
    }
    vec3 lighting = ambient + diffuse;
    vec4 texColor = texture(ourTexture, vTexCoord);
    FragColor = vec4(lighting, 1.0) * texColor;
}
)";

const char* gouraudVertexSrc = R"(#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec2 aTexCoord;
layout (location = 2) in vec3 aNormal;

out vec2 vTexCoord;
out vec3 LightResult;

uniform mat4 model;
uniform mat4 view;
uniform mat4 projection;
uniform mat3 normalMatrix;
uniform vec3 lightPos;
uniform vec3 lightColor;
uniform float ambientStrength;
uniform int noMaxClamp;

void main() {
    vec3 FragPos = vec3(model * vec4(aPos, 1.0));
    vec3 norm = normalize(normalMatrix * aNormal);
    vec3 lightDir = normalize(lightPos - FragPos);
    float diffDot = dot(norm, lightDir);
    float diff = (noMaxClamp != 0) ? diffDot : max(diffDot, 0.0);
    vec3 ambient = ambientStrength * lightColor;
    LightResult = ambient + diff * lightColor;
    vTexCoord = aTexCoord;
    gl_Position = projection * view * vec4(FragPos, 1.0);
}
)";

const char* gouraudFragmentSrc = R"(#version 330 core
in vec2 vTexCoord;
in vec3 LightResult;
out vec4 FragColor;

uniform sampler2D ourTexture;

void main() {
    FragColor = vec4(LightResult, 1.0) * texture(ourTexture, vTexCoord);
}
)";

const char* lampVertexSrc = R"(#version 330 core
layout (location = 0) in vec3 aPos;
uniform mat4 model;
uniform mat4 view;
uniform mat4 projection;
void main() {
    gl_Position = projection * view * model * vec4(aPos, 1.0);
}
)";

const char* lampFragmentSrc = R"(#version 330 core
out vec4 FragColor;
void main() {
    FragColor = vec4(1.0);
}
)";

GLuint compileShader(GLenum type, const char* source) {
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);

    GLint ok = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        std::cerr << "Shader error: " << log << '\n';
    }
    return shader;
}

GLuint createProgram(const char* vsSrc, const char* fsSrc) {
    GLuint vs = compileShader(GL_VERTEX_SHADER, vsSrc);
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, fsSrc);

    GLuint program = glCreateProgram();
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glLinkProgram(program);

    GLint ok = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetProgramInfoLog(program, sizeof(log), nullptr, log);
        std::cerr << "Program link error: " << log << '\n';
    }

    glDeleteShader(vs);
    glDeleteShader(fs);
    return program;
}

GLuint loadTexture(const char* path) {
    GLuint id = 0;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    stbi_set_flip_vertically_on_load(true);
    int w = 0, h = 0, n = 0;
    unsigned char* data = stbi_load(path, &w, &h, &n, 0);
    if (data) {
        GLenum fmt = (n == 4) ? GL_RGBA : GL_RGB;
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, fmt, w, h, 0, fmt, GL_UNSIGNED_BYTE, data);
        glGenerateMipmap(GL_TEXTURE_2D);
        std::cout << path << " " << w << "x" << h << " channels: " << n << '\n';
    } else {
        std::cerr << "Failed to load texture: " << path << '\n';
        glDeleteTextures(1, &id);
        id = 0;
    }

    stbi_image_free(data);
    return id;
}

void framebufferCallback(GLFWwindow*, int width, int height) {
    gWidth = width;
    gHeight = (height > 0) ? height : 1;
    glViewport(0, 0, width, height);
}

void mouseCallback(GLFWwindow*, double xpos, double ypos) {
    if (firstMouse) {
        lastX = static_cast<float>(xpos);
        lastY = static_cast<float>(ypos);
        firstMouse = false;
    }

    float xoffset = static_cast<float>(xpos) - lastX;
    float yoffset = lastY - static_cast<float>(ypos);
    lastX = static_cast<float>(xpos);
    lastY = static_cast<float>(ypos);

    if (invertY) {
        yoffset = -yoffset;
    }

    constexpr float sensitivity = 0.1f;
    yaw += xoffset * sensitivity;
    pitch = std::clamp(pitch + yoffset * sensitivity, -89.0f, 89.0f);

    glm::vec3 direction;
    direction.x = std::cos(glm::radians(yaw)) * std::cos(glm::radians(pitch));
    direction.y = std::sin(glm::radians(pitch));
    direction.z = std::sin(glm::radians(yaw)) * std::cos(glm::radians(pitch));
    camFront = glm::normalize(direction);
}

void scrollCallback(GLFWwindow*, double, double yoffset) {
    fov = std::clamp(fov - static_cast<float>(yoffset), 1.0f, 90.0f);
}

bool justPressed(GLFWwindow* window, int key, bool& prevState) {
    const bool down = (glfwGetKey(window, key) == GLFW_PRESS);
    const bool triggered = (down && !prevState);
    prevState = down;
    return triggered;
}

void processToggles(GLFWwindow* window) {
    static bool pF1 = false, pF2 = false, pF3 = false, pF5 = false;
    static bool pI = false, pTab = false, pR = false;
    static bool pB = false, pD = false, pC = false, pV = false;

    if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS) {
        glfwSetWindowShouldClose(window, true);
    }
    if (justPressed(window, GLFW_KEY_F1, pF1)) {
        orbitLight = !orbitLight;
        std::cout << "Orbit light (Task 1): " << orbitLight << '\n';
    }
    if (justPressed(window, GLFW_KEY_F2, pF2)) {
        noMaxClamp = !noMaxClamp;
        if (noMaxClamp && ambientStrength < 0.4f) ambientStrength = 0.4f;
        std::cout << "No max clamp (Task 2): " << noMaxClamp << ", ambient=" << ambientStrength << '\n';
    }
    if (justPressed(window, GLFW_KEY_F3, pF3)) {
        normalMode = (normalMode + 1) % 3;
        std::cout << "Normal mode (Task 3): " << normalMode
                  << " (0=transpose(inverse), 1=mat3(model), 2=no scale)\n";
    }
    if (justPressed(window, GLFW_KEY_F5, pF5)) {
        gouraudMode = !gouraudMode;
        std::cout << "Gouraud mode (Task 5): " << gouraudMode << '\n';
    }
    if (justPressed(window, GLFW_KEY_I, pI)) {
        invertY = !invertY;
        std::cout << "Invert Y: " << invertY << '\n';
    }
    if (justPressed(window, GLFW_KEY_TAB, pTab)) {
        wireframe = !wireframe;
        std::cout << "Wireframe: " << wireframe << '\n';
    }
    if (justPressed(window, GLFW_KEY_R, pR)) {
        camPos = glm::vec3(0.0f, 0.0f, 3.0f);
        camFront = glm::vec3(0.0f, 0.0f, -1.0f);
        yaw = -90.0f;
        pitch = 0.0f;
        fov = 45.0f;
        ambientStrength = 0.1f;
        orbitLight = false;
        noMaxClamp = false;
        normalMode = 0;
        gouraudMode = false;
        directionalLight = false;
        colorCycleLight = false;
        dualLight = false;
        std::cout << "Reset all to base Week 13 state\n";
    }
    if (justPressed(window, GLFW_KEY_B, pB)) {
        showLamp = !showLamp;
        std::cout << "Show lamp cube (Q1): " << showLamp << '\n';
    }
    if (justPressed(window, GLFW_KEY_D, pD)) {
        directionalLight = !directionalLight;
        std::cout << "Directional light (Q2): " << directionalLight << '\n';
    }
    if (justPressed(window, GLFW_KEY_C, pC)) {
        colorCycleLight = !colorCycleLight;
        std::cout << "Color cycle light (Q3): " << colorCycleLight << '\n';
    }
    if (justPressed(window, GLFW_KEY_V, pV)) {
        dualLight = !dualLight;
        std::cout << "Dual light (Q4): " << dualLight << '\n';
    }
}

int main() {
    if (!glfwInit()) return -1;

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    GLFWwindow* window = glfwCreateWindow(gWidth, gHeight, "Week 13 - Diffuse Lighting", nullptr, nullptr);
    if (!window) {
        glfwTerminate();
        return -1;
    }

    glfwMakeContextCurrent(window);
    glfwSetFramebufferSizeCallback(window, framebufferCallback);
    glfwSetCursorPosCallback(window, mouseCallback);
    glfwSetScrollCallback(window, scrollCallback);
    glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);

    if (!gladLoadGL(glfwGetProcAddress)) {
        glfwTerminate();
        return -1;
    }

    // 36 төбе: позиция (3) + UV (2) + нормаль (3) => stride = 8 float
    const float vertices[] = {
        // Артқы жақ (z = -0.5), нормаль (0, 0, -1)
        -0.5f, -0.5f, -0.5f,  0.0f, 0.0f,  0.0f,  0.0f, -1.0f,
         0.5f,  0.5f, -0.5f,  1.0f, 1.0f,  0.0f,  0.0f, -1.0f,
         0.5f, -0.5f, -0.5f,  1.0f, 0.0f,  0.0f,  0.0f, -1.0f,
         0.5f,  0.5f, -0.5f,  1.0f, 1.0f,  0.0f,  0.0f, -1.0f,
        -0.5f, -0.5f, -0.5f,  0.0f, 0.0f,  0.0f,  0.0f, -1.0f,
        -0.5f,  0.5f, -0.5f,  0.0f, 1.0f,  0.0f,  0.0f, -1.0f,

        // Алдыңғы жақ (z = +0.5), нормаль (0, 0, 1)
        -0.5f, -0.5f,  0.5f,  0.0f, 0.0f,  0.0f,  0.0f,  1.0f,
         0.5f, -0.5f,  0.5f,  1.0f, 0.0f,  0.0f,  0.0f,  1.0f,
         0.5f,  0.5f,  0.5f,  1.0f, 1.0f,  0.0f,  0.0f,  1.0f,
         0.5f,  0.5f,  0.5f,  1.0f, 1.0f,  0.0f,  0.0f,  1.0f,
        -0.5f,  0.5f,  0.5f,  0.0f, 1.0f,  0.0f,  0.0f,  1.0f,
        -0.5f, -0.5f,  0.5f,  0.0f, 0.0f,  0.0f,  0.0f,  1.0f,

        // Сол жақ (x = -0.5), нормаль (-1, 0, 0)
        -0.5f,  0.5f,  0.5f,  1.0f, 0.0f, -1.0f,  0.0f,  0.0f,
        -0.5f,  0.5f, -0.5f,  1.0f, 1.0f, -1.0f,  0.0f,  0.0f,
        -0.5f, -0.5f, -0.5f,  0.0f, 1.0f, -1.0f,  0.0f,  0.0f,
        -0.5f, -0.5f, -0.5f,  0.0f, 1.0f, -1.0f,  0.0f,  0.0f,
        -0.5f, -0.5f,  0.5f,  0.0f, 0.0f, -1.0f,  0.0f,  0.0f,
        -0.5f,  0.5f,  0.5f,  1.0f, 0.0f, -1.0f,  0.0f,  0.0f,

        // Оң жақ (x = +0.5), нормаль (1, 0, 0)
         0.5f,  0.5f,  0.5f,  1.0f, 0.0f,  1.0f,  0.0f,  0.0f,
         0.5f, -0.5f, -0.5f,  0.0f, 1.0f,  1.0f,  0.0f,  0.0f,
         0.5f,  0.5f, -0.5f,  1.0f, 1.0f,  1.0f,  0.0f,  0.0f,
         0.5f, -0.5f, -0.5f,  0.0f, 1.0f,  1.0f,  0.0f,  0.0f,
         0.5f,  0.5f,  0.5f,  1.0f, 0.0f,  1.0f,  0.0f,  0.0f,
         0.5f, -0.5f,  0.5f,  0.0f, 0.0f,  1.0f,  0.0f,  0.0f,

        // Төменгі жақ (y = -0.5), нормаль (0, -1, 0)
        -0.5f, -0.5f, -0.5f,  0.0f, 1.0f,  0.0f, -1.0f,  0.0f,
         0.5f, -0.5f, -0.5f,  1.0f, 1.0f,  0.0f, -1.0f,  0.0f,
         0.5f, -0.5f,  0.5f,  1.0f, 0.0f,  0.0f, -1.0f,  0.0f,
         0.5f, -0.5f,  0.5f,  1.0f, 0.0f,  0.0f, -1.0f,  0.0f,
        -0.5f, -0.5f,  0.5f,  0.0f, 0.0f,  0.0f, -1.0f,  0.0f,
        -0.5f, -0.5f, -0.5f,  0.0f, 1.0f,  0.0f, -1.0f,  0.0f,

        // Жоғарғы жақ (y = +0.5), нормаль (0, 1, 0)
        -0.5f,  0.5f, -0.5f,  0.0f, 1.0f,  0.0f,  1.0f,  0.0f,
         0.5f,  0.5f,  0.5f,  1.0f, 0.0f,  0.0f,  1.0f,  0.0f,
         0.5f,  0.5f, -0.5f,  1.0f, 1.0f,  0.0f,  1.0f,  0.0f,
         0.5f,  0.5f,  0.5f,  1.0f, 0.0f,  0.0f,  1.0f,  0.0f,
        -0.5f,  0.5f, -0.5f,  0.0f, 1.0f,  0.0f,  1.0f,  0.0f,
        -0.5f,  0.5f,  0.5f,  0.0f, 0.0f,  0.0f,  1.0f,  0.0f
    };

    GLuint vao = 0, vbo = 0;
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);

    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);

    constexpr GLsizei stride = 8 * sizeof(float);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, (void*)0);
    glEnableVertexAttribArray(0);

    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, stride, (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(1);

    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, stride, (void*)(5 * sizeof(float)));
    glEnableVertexAttribArray(2);

    GLuint phongProgram = createProgram(phongVertexSrc, phongFragmentSrc);
    GLuint gouraudProgram = createProgram(gouraudVertexSrc, gouraudFragmentSrc);
    GLuint lampProgram = createProgram(lampVertexSrc, lampFragmentSrc);

    const std::string texPath = std::string(ASSET_DIR) + "/container.png";
    GLuint texId = loadTexture(texPath.c_str());
    if (!texId) texId = loadTexture("../../assets/container.png");
    if (!texId) {
        glDeleteVertexArrays(1, &vao);
        glDeleteBuffers(1, &vbo);
        glDeleteProgram(phongProgram);
        glDeleteProgram(gouraudProgram);
        glDeleteProgram(lampProgram);
        glfwTerminate();
        return -1;
    }

    const glm::vec3 cubePositions[] = {
        {0.0f, 0.0f, 0.0f},
        {2.0f, 0.5f, -2.0f},
        {-1.8f, -0.3f, -1.0f},
        {1.2f, -0.8f, -3.5f},
        {-2.2f, 1.0f, -4.0f}
    };

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glFrontFace(GL_CCW);

    glUseProgram(phongProgram);
    glUniform1i(glGetUniformLocation(phongProgram, "ourTexture"), 0);
    glUseProgram(gouraudProgram);
    glUniform1i(glGetUniformLocation(gouraudProgram, "ourTexture"), 0);

    std::cout << "Controls: WASD/Mouse camera, 0/9 ambient, F1 orbit light, F2 no-max, "
              << "F3 normal matrix mode, F5 Gouraud, B lamp, D dir light, C color cycle, V dual light, R reset\n";

    float lastFrame = static_cast<float>(glfwGetTime());
    while (!glfwWindowShouldClose(window)) {
        const float now = static_cast<float>(glfwGetTime());
        const float dt = now - lastFrame;
        lastFrame = now;

        processToggles(window);

        if (glfwGetKey(window, GLFW_KEY_0) == GLFW_PRESS) {
            ambientStrength = std::clamp(ambientStrength + 0.3f * dt, 0.0f, 0.5f);
        }
        if (glfwGetKey(window, GLFW_KEY_9) == GLFW_PRESS) {
            ambientStrength = std::clamp(ambientStrength - 0.3f * dt, 0.0f, 0.5f);
        }

        float speed = 2.5f * dt;
        if (glfwGetKey(window, GLFW_KEY_LEFT_CONTROL) == GLFW_PRESS) speed *= 2.0f;
        if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS) camPos += speed * camFront;
        if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS) camPos -= speed * camFront;

        const glm::vec3 right = glm::normalize(glm::cross(camFront, camUp));
        if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS) camPos -= speed * right;
        if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS) camPos += speed * right;
        if (glfwGetKey(window, GLFW_KEY_SPACE) == GLFW_PRESS) camPos += speed * camUp;
        if (glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS) camPos -= speed * camUp;

        glm::vec3 lightPos = orbitLight
            ? glm::vec3(1.5f * std::sin(now), 1.0f, 1.5f * std::cos(now))
            : glm::vec3(1.2f, 1.0f, 2.0f);

        glm::vec3 lightColor = colorCycleLight
            ? glm::vec3(
                  std::sin(now * 2.0f) * 0.5f + 0.5f,
                  std::sin(now * 0.7f) * 0.5f + 0.5f,
                  std::sin(now * 1.3f) * 0.5f + 0.5f)
            : glm::vec3(1.0f, 1.0f, 1.0f);

        const glm::vec3 lightPos2(-1.5f, 1.2f, 1.5f);
        const glm::vec3 lightColor2(0.2f, 0.5f, 1.0f);
        const glm::vec3 lightDirection(-0.2f, -1.0f, -0.3f);

        glPolygonMode(GL_FRONT_AND_BACK, wireframe ? GL_LINE : GL_FILL);
        glClearColor(0.08f, 0.09f, 0.12f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        const float aspect = (gHeight > 0) ? (static_cast<float>(gWidth) / gHeight) : 1.0f;
        const glm::mat4 projection = glm::perspective(glm::radians(fov), aspect, 0.1f, 120.0f);
        const glm::mat4 view = glm::lookAt(camPos, camPos + camFront, camUp);

        GLuint activeProg = gouraudMode ? gouraudProgram : phongProgram;
        glUseProgram(activeProg);
        glUniformMatrix4fv(glGetUniformLocation(activeProg, "view"), 1, GL_FALSE, glm::value_ptr(view));
        glUniformMatrix4fv(glGetUniformLocation(activeProg, "projection"), 1, GL_FALSE, glm::value_ptr(projection));
        glUniform3fv(glGetUniformLocation(activeProg, "lightPos"), 1, glm::value_ptr(lightPos));
        glUniform3fv(glGetUniformLocation(activeProg, "lightColor"), 1, glm::value_ptr(lightColor));
        glUniform1f(glGetUniformLocation(activeProg, "ambientStrength"), ambientStrength);
        glUniform1i(glGetUniformLocation(activeProg, "noMaxClamp"), noMaxClamp ? 1 : 0);

        if (!gouraudMode) {
            glUniform1i(glGetUniformLocation(phongProgram, "directionalLight"), directionalLight ? 1 : 0);
            glUniform3fv(glGetUniformLocation(phongProgram, "lightDirection"), 1, glm::value_ptr(lightDirection));
            glUniform1i(glGetUniformLocation(phongProgram, "dualLight"), dualLight ? 1 : 0);
            glUniform3fv(glGetUniformLocation(phongProgram, "lightPos2"), 1, glm::value_ptr(lightPos2));
            glUniform3fv(glGetUniformLocation(phongProgram, "lightColor2"), 1, glm::value_ptr(lightColor2));
        }

        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, texId);
        glBindVertexArray(vao);

        const int count = static_cast<int>(sizeof(cubePositions) / sizeof(cubePositions[0]));
        for (int i = 0; i < count; ++i) {
            glm::mat4 model(1.0f);
            if (i == 0 && normalMode != 0) {
                if (normalMode == 1) {
                    // 3-тапсырма (А нұсқасы — қате): алдымен бұру, сосын созу, бірақ mat3(model) нормаль матрицасы қолданылған
                    model = glm::scale(model, glm::vec3(1.0f, 2.5f, 1.0f));
                    model = glm::rotate(model, glm::radians(45.0f), glm::vec3(0.0f, 0.0f, 1.0f));
                } else if (normalMode == 2) {
                    // 3-тапсырма (scale жоқ нұсқа)
                    model = glm::translate(model, cubePositions[0]);
                    model = glm::rotate(model, glm::radians(45.0f), glm::vec3(0.0f, 0.0f, 1.0f));
                }
            } else {
                model = glm::translate(model, cubePositions[i]);
                model = glm::rotate(model, now * (0.25f + i * 0.04f), glm::vec3(0.3f, 1.0f, 0.1f));
            }

            glm::mat3 normalMatrix(1.0f);
            if (i == 0 && normalMode == 1) {
                normalMatrix = glm::mat3(model);
            } else {
                normalMatrix = glm::transpose(glm::inverse(glm::mat3(model)));
            }

            glUniformMatrix4fv(glGetUniformLocation(activeProg, "model"), 1, GL_FALSE, glm::value_ptr(model));
            glUniformMatrix3fv(glGetUniformLocation(activeProg, "normalMatrix"), 1, GL_FALSE, glm::value_ptr(normalMatrix));
            glDrawArrays(GL_TRIANGLES, 0, 36);
        }

        if (showLamp && !directionalLight) {
            glUseProgram(lampProgram);
            glm::mat4 lampModel = glm::translate(glm::mat4(1.0f), lightPos);
            lampModel = glm::scale(lampModel, glm::vec3(0.1f));
            glUniformMatrix4fv(glGetUniformLocation(lampProgram, "model"), 1, GL_FALSE, glm::value_ptr(lampModel));
            glUniformMatrix4fv(glGetUniformLocation(lampProgram, "view"), 1, GL_FALSE, glm::value_ptr(view));
            glUniformMatrix4fv(glGetUniformLocation(lampProgram, "projection"), 1, GL_FALSE, glm::value_ptr(projection));
            glBindVertexArray(vao);
            glDrawArrays(GL_TRIANGLES, 0, 36);
        }

        glfwSwapBuffers(window);
        glfwPollEvents();
    }

    glDeleteTextures(1, &texId);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteProgram(phongProgram);
    glDeleteProgram(gouraudProgram);
    glDeleteProgram(lampProgram);
    glfwTerminate();
    return 0;
}
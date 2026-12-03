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

// 14-апта материал, әлсіреу және тапсырма параметрлері
bool useBlinn = true;
float shininess = 32.0f;
std::string materialName = "Default";
glm::vec3 matAmbient(1.0f, 1.0f, 1.0f);
glm::vec3 matDiffuse(1.0f, 1.0f, 1.0f);
glm::vec3 matSpecular(1.0f, 1.0f, 1.0f);

// Әлсіреу коэффициенттері (4-тапсырма: 1, 2, 3 пернелері)
float attKc = 1.0f;
float attKl = 0.09f;
float attKq = 0.032f;

// Жылтырлық картасы режимі (5-тапсырма: 0=қалыпты, 1=картасыз, 2=терістелген)
int specMapMode = 0;

// Қосымша және тапсырма режимдері
bool moveLight = false;
bool colorCycle = false;
bool dualLight = false;
bool spotlightMode = false;

const char* vertexSrc = R"(#version 330 core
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

const char* fragmentSrc = R"(#version 330 core
struct Material {
    vec3 ambient;
    vec3 diffuse;
    vec3 specular;
    float shininess;
};

struct Light {
    vec3 position;
    vec3 direction;
    float cutOff;
    float outerCutOff;
    vec3 ambient;
    vec3 diffuse;
    vec3 specular;
    float Kc;
    float Kl;
    float Kq;
};

in vec3 FragPos;
in vec3 Normal;
in vec2 vTexCoord;
out vec4 FragColor;

uniform sampler2D diffuseMap;
uniform sampler2D specularMap;
uniform vec3 viewPos;
uniform Material material;
uniform Light light;
uniform bool useBlinn;
uniform int specMapMode;
uniform bool dualLight;
uniform Light light2;
uniform bool spotlightMode;

vec3 calcLightContribution(Light l, vec3 norm, vec3 viewDir, vec3 texDiff, vec3 texSpec) {
    vec3 lightDir = normalize(l.position - FragPos);
    float diff = max(dot(norm, lightDir), 0.0);

    float specFactor = 0.0;
    if (useBlinn) {
        vec3 halfway = normalize(lightDir + viewDir);
        specFactor = pow(max(dot(norm, halfway), 0.0), material.shininess);
    } else {
        vec3 reflectDir = reflect(-lightDir, norm);
        specFactor = pow(max(dot(reflectDir, viewDir), 0.0), material.shininess);
    }

    float d = length(l.position - FragPos);
    float denom = l.Kc + l.Kl * d + l.Kq * d * d;
    float att = (denom > 0.0001) ? (1.0 / denom) : 1.0;

    float spotIntensity = 1.0;
    if (spotlightMode) {
        vec3 spotDir = normalize(-l.direction);
        float theta = dot(normalize(FragPos - l.position), normalize(l.direction));
        float epsilon = max(l.cutOff - l.outerCutOff, 0.0001);
        spotIntensity = clamp((theta - l.outerCutOff) / epsilon, 0.0, 1.0);
    }

    vec3 ambient = l.ambient * material.ambient * texDiff;
    vec3 diffuse = l.diffuse * diff * material.diffuse * texDiff;
    vec3 specular = l.specular * specFactor * material.specular * texSpec;

    ambient *= att;
    diffuse *= att * spotIntensity;
    specular *= att * spotIntensity;

    return ambient + diffuse + specular;
}

void main() {
    vec3 norm = normalize(Normal);
    vec3 viewDir = normalize(viewPos - FragPos);
    vec3 texDiff = texture(diffuseMap, vTexCoord).rgb;

    vec3 texSpec = texture(specularMap, vTexCoord).rgb;
    if (specMapMode == 1) {
        texSpec = vec3(1.0);
    } else if (specMapMode == 2) {
        texSpec = vec3(1.0) - texSpec;
    }

    vec3 result = calcLightContribution(light, norm, viewDir, texDiff, texSpec);
    if (dualLight) {
        result += calcLightContribution(light2, norm, viewDir, texDiff, texSpec);
    }

    FragColor = vec4(result, 1.0);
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

void updateWindowTitle(GLFWwindow* window) {
    std::string title = "Week 14 | " + std::string(useBlinn ? "Blinn-Phong" : "Phong") +
                        " | Mat: " + materialName +
                        " | Shininess: " + std::to_string(static_cast<int>(std::round(shininess)));
    glfwSetWindowTitle(window, title.c_str());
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
    static bool pB = false, pO = false, p1 = false, p2 = false, p3 = false;
    static bool pM = false, pF1 = false, pF2 = false, pF3 = false;
    static bool pC = false, pV = false, pP = false, pI = false, pTab = false, pR = false;

    if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS) {
        glfwSetWindowShouldClose(window, true);
    }
    if (justPressed(window, GLFW_KEY_B, pB)) {
        useBlinn = !useBlinn;
        updateWindowTitle(window);
        std::cout << "Model: " << (useBlinn ? "Blinn-Phong" : "Phong") << '\n';
    }
    if (justPressed(window, GLFW_KEY_O, pO)) {
        moveLight = !moveLight;
        std::cout << "Moving light (Task 3): " << moveLight << '\n';
    }
    if (justPressed(window, GLFW_KEY_1, p1)) {
        attKc = 1.0f; attKl = 0.7f; attKq = 1.8f;
        std::cout << "Attenuation preset 1 (dist ~7): Kc=1.0, Kl=0.7, Kq=1.8\n";
    }
    if (justPressed(window, GLFW_KEY_2, p2)) {
        attKc = 1.0f; attKl = 0.22f; attKq = 0.20f;
        std::cout << "Attenuation preset 2 (dist ~20): Kc=1.0, Kl=0.22, Kq=0.20\n";
    }
    if (justPressed(window, GLFW_KEY_3, p3)) {
        attKc = 1.0f; attKl = 0.045f; attKq = 0.0075f;
        std::cout << "Attenuation preset 3 (dist ~100): Kc=1.0, Kl=0.045, Kq=0.0075\n";
    }
    if (justPressed(window, GLFW_KEY_M, pM)) {
        specMapMode = (specMapMode + 1) % 3;
        std::cout << "Specular map mode (Task 5): " << specMapMode
                  << " (0=normal map, 1=no map vec3(1.0), 2=inverted map)\n";
    }
    if (justPressed(window, GLFW_KEY_F1, pF1)) {
        materialName = "Rubber";
        matAmbient = glm::vec3(1.0f);
        matDiffuse = glm::vec3(1.0f);
        matSpecular = glm::vec3(0.1f, 0.1f, 0.1f);
        shininess = 4.0f;
        updateWindowTitle(window);
        std::cout << "Material: Rubber (specular=0.1, shininess=4)\n";
    }
    if (justPressed(window, GLFW_KEY_F2, pF2)) {
        materialName = "Plastic";
        matAmbient = glm::vec3(1.0f);
        matDiffuse = glm::vec3(1.0f);
        matSpecular = glm::vec3(0.6f, 0.6f, 0.6f);
        shininess = 32.0f;
        updateWindowTitle(window);
        std::cout << "Material: Plastic (specular=0.6, shininess=32)\n";
    }
    if (justPressed(window, GLFW_KEY_F3, pF3)) {
        materialName = "Chrome";
        matAmbient = glm::vec3(1.0f);
        matDiffuse = glm::vec3(1.0f);
        matSpecular = glm::vec3(1.0f, 1.0f, 1.0f);
        shininess = 128.0f;
        updateWindowTitle(window);
        std::cout << "Material: Chrome (specular=1.0, shininess=128)\n";
    }
    if (justPressed(window, GLFW_KEY_C, pC)) {
        colorCycle = !colorCycle;
        std::cout << "Color cycle (Q2): " << colorCycle << '\n';
    }
    if (justPressed(window, GLFW_KEY_V, pV)) {
        dualLight = !dualLight;
        std::cout << "Dual light (Q3): " << dualLight << '\n';
    }
    if (justPressed(window, GLFW_KEY_P, pP)) {
        spotlightMode = !spotlightMode;
        std::cout << "Spotlight (Q4): " << spotlightMode << '\n';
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
        useBlinn = true;
        shininess = 32.0f;
        materialName = "Default";
        matAmbient = glm::vec3(1.0f);
        matDiffuse = glm::vec3(1.0f);
        matSpecular = glm::vec3(1.0f);
        attKc = 1.0f; attKl = 0.09f; attKq = 0.032f;
        specMapMode = 0;
        moveLight = false;
        colorCycle = false;
        dualLight = false;
        spotlightMode = false;
        updateWindowTitle(window);
        std::cout << "Reset all to default Week 14 state\n";
    }
}

int main() {
    if (!glfwInit()) return -1;

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    GLFWwindow* window = glfwCreateWindow(gWidth, gHeight, "Week 14 | Blinn-Phong | Default | Shininess: 32", nullptr, nullptr);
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

    GLuint shader = createProgram(vertexSrc, fragmentSrc);
    GLuint lampShader = createProgram(lampVertexSrc, lampFragmentSrc);

    const std::string diffPath = std::string(ASSET_DIR) + "/container.png";
    const std::string specPath = std::string(ASSET_DIR) + "/container_specular.png";

    GLuint diffuseTex = loadTexture(diffPath.c_str());
    if (!diffuseTex) diffuseTex = loadTexture("../../assets/container.png");

    GLuint specularTex = loadTexture(specPath.c_str());
    if (!specularTex) specularTex = loadTexture("../../assets/container_specular.png");

    if (!diffuseTex || !specularTex) {
        if (diffuseTex) glDeleteTextures(1, &diffuseTex);
        if (specularTex) glDeleteTextures(1, &specularTex);
        glDeleteVertexArrays(1, &vao);
        glDeleteBuffers(1, &vbo);
        glDeleteProgram(shader);
        glDeleteProgram(lampShader);
        glfwTerminate();
        return -1;
    }

    // 4-тапсырма: z = 0-ден z = -40-қа дейін 8 куб
    const glm::vec3 cubePositions[] = {
        { 0.0f,  0.0f,   0.0f},
        { 1.8f,  0.4f,  -4.0f},
        {-1.8f, -0.3f,  -9.0f},
        { 1.5f,  0.6f, -15.0f},
        {-1.6f, -0.4f, -21.0f},
        { 1.4f,  0.3f, -27.0f},
        {-1.5f, -0.2f, -34.0f},
        { 0.5f,  0.5f, -40.0f}
    };

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glFrontFace(GL_CCW);

    glUseProgram(shader);
    glUniform1i(glGetUniformLocation(shader, "diffuseMap"), 0);
    glUniform1i(glGetUniformLocation(shader, "specularMap"), 1);

    std::cout << "Controls: WASD/Mouse camera, B Blinn/Phong, [/] shininess, O move light, "
              << "1/2/3 attenuation, M specMap mode, F1-F3 materials, C color, V dual light, P spotlight, R reset\n";

    float lastFrame = static_cast<float>(glfwGetTime());
    float lastTitleShininess = shininess;

    while (!glfwWindowShouldClose(window)) {
        const float now = static_cast<float>(glfwGetTime());
        const float dt = now - lastFrame;
        lastFrame = now;

        processToggles(window);

        if (glfwGetKey(window, GLFW_KEY_RIGHT_BRACKET) == GLFW_PRESS) {
            shininess = std::min(256.0f, shininess * (1.0f + 1.5f * dt));
        }
        if (glfwGetKey(window, GLFW_KEY_LEFT_BRACKET) == GLFW_PRESS) {
            shininess = std::max(2.0f, shininess / (1.0f + 1.5f * dt));
        }
        if (std::abs(shininess - lastTitleShininess) >= 0.5f) {
            lastTitleShininess = shininess;
            updateWindowTitle(window);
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

        glm::vec3 lightPos = moveLight
            ? glm::vec3(
                  2.0f * std::sin(now * 0.7f),
                  1.0f + 0.5f * std::sin(now * 0.4f),
                  2.0f * std::cos(now * 0.7f))
            : glm::vec3(1.2f, 1.0f, 2.0f);

        glm::vec3 dynamicDiffuse = colorCycle
            ? glm::vec3(
                  std::sin(now * 2.0f) * 0.5f + 0.5f,
                  std::sin(now * 0.7f) * 0.5f + 0.5f,
                  std::sin(now * 1.3f) * 0.5f + 0.5f)
            : glm::vec3(0.8f, 0.8f, 0.8f);

        glm::vec3 dynamicSpecular = colorCycle
            ? glm::vec3(
                  std::cos(now * 1.7f) * 0.5f + 0.5f,
                  std::sin(now * 1.1f) * 0.5f + 0.5f,
                  std::cos(now * 0.9f) * 0.5f + 0.5f)
            : glm::vec3(1.0f, 1.0f, 1.0f);

        glPolygonMode(GL_FRONT_AND_BACK, wireframe ? GL_LINE : GL_FILL);
        glClearColor(0.06f, 0.07f, 0.10f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        const float aspect = (gHeight > 0) ? (static_cast<float>(gWidth) / gHeight) : 1.0f;
        const glm::mat4 projection = glm::perspective(glm::radians(fov), aspect, 0.1f, 120.0f);
        const glm::mat4 view = glm::lookAt(camPos, camPos + camFront, camUp);

        glUseProgram(shader);
        glUniformMatrix4fv(glGetUniformLocation(shader, "view"), 1, GL_FALSE, glm::value_ptr(view));
        glUniformMatrix4fv(glGetUniformLocation(shader, "projection"), 1, GL_FALSE, glm::value_ptr(projection));
        glUniform3fv(glGetUniformLocation(shader, "viewPos"), 1, glm::value_ptr(camPos));

        glUniform3fv(glGetUniformLocation(shader, "material.ambient"), 1, glm::value_ptr(matAmbient));
        glUniform3fv(glGetUniformLocation(shader, "material.diffuse"), 1, glm::value_ptr(matDiffuse));
        glUniform3fv(glGetUniformLocation(shader, "material.specular"), 1, glm::value_ptr(matSpecular));
        glUniform1f(glGetUniformLocation(shader, "material.shininess"), shininess);

        glm::vec3 spotDir = spotlightMode ? camFront : glm::normalize(-lightPos);
        glUniform3fv(glGetUniformLocation(shader, "light.position"), 1, glm::value_ptr(lightPos));
        glUniform3fv(glGetUniformLocation(shader, "light.direction"), 1, glm::value_ptr(spotDir));
        glUniform1f(glGetUniformLocation(shader, "light.cutOff"), std::cos(glm::radians(12.5f)));
        glUniform1f(glGetUniformLocation(shader, "light.outerCutOff"), std::cos(glm::radians(17.5f)));
        glUniform3f(glGetUniformLocation(shader, "light.ambient"), 0.2f, 0.2f, 0.2f);
        glUniform3fv(glGetUniformLocation(shader, "light.diffuse"), 1, glm::value_ptr(dynamicDiffuse));
        glUniform3fv(glGetUniformLocation(shader, "light.specular"), 1, glm::value_ptr(dynamicSpecular));
        glUniform1f(glGetUniformLocation(shader, "light.Kc"), attKc);
        glUniform1f(glGetUniformLocation(shader, "light.Kl"), attKl);
        glUniform1f(glGetUniformLocation(shader, "light.Kq"), attKq);

        glUniform1i(glGetUniformLocation(shader, "useBlinn"), useBlinn ? 1 : 0);
        glUniform1i(glGetUniformLocation(shader, "specMapMode"), specMapMode);
        glUniform1i(glGetUniformLocation(shader, "dualLight"), dualLight ? 1 : 0);
        glUniform1i(glGetUniformLocation(shader, "spotlightMode"), spotlightMode ? 1 : 0);

        const glm::vec3 lightPos2(-2.0f, 1.5f, 1.5f);
        glUniform3fv(glGetUniformLocation(shader, "light2.position"), 1, glm::value_ptr(lightPos2));
        glUniform3fv(glGetUniformLocation(shader, "light2.direction"), 1, glm::value_ptr(glm::normalize(-lightPos2)));
        glUniform1f(glGetUniformLocation(shader, "light2.cutOff"), std::cos(glm::radians(12.5f)));
        glUniform1f(glGetUniformLocation(shader, "light2.outerCutOff"), std::cos(glm::radians(17.5f)));
        glUniform3f(glGetUniformLocation(shader, "light2.ambient"), 0.05f, 0.05f, 0.1f);
        glUniform3f(glGetUniformLocation(shader, "light2.diffuse"), 0.2f, 0.5f, 1.0f);
        glUniform3f(glGetUniformLocation(shader, "light2.specular"), 0.4f, 0.8f, 1.0f);
        glUniform1f(glGetUniformLocation(shader, "light2.Kc"), attKc);
        glUniform1f(glGetUniformLocation(shader, "light2.Kl"), attKl);
        glUniform1f(glGetUniformLocation(shader, "light2.Kq"), attKq);

        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, diffuseTex);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, specularTex);
        glBindVertexArray(vao);

        const int count = static_cast<int>(sizeof(cubePositions) / sizeof(cubePositions[0]));
        for (int i = 0; i < count; ++i) {
            glm::mat4 model = glm::translate(glm::mat4(1.0f), cubePositions[i]);
            model = glm::rotate(model, now * (0.25f + i * 0.04f), glm::vec3(0.3f, 1.0f, 0.1f));
            glm::mat3 normalMatrix = glm::transpose(glm::inverse(glm::mat3(model)));

            glUniformMatrix4fv(glGetUniformLocation(shader, "model"), 1, GL_FALSE, glm::value_ptr(model));
            glUniformMatrix3fv(glGetUniformLocation(shader, "normalMatrix"), 1, GL_FALSE, glm::value_ptr(normalMatrix));
            glDrawArrays(GL_TRIANGLES, 0, 36);
        }

        // 3-тапсырма: жарық көзін кішкентай ақ куб ретінде сызу
        glUseProgram(lampShader);
        glm::mat4 lampModel = glm::translate(glm::mat4(1.0f), lightPos);
        lampModel = glm::scale(lampModel, glm::vec3(0.12f));
        glUniformMatrix4fv(glGetUniformLocation(lampShader, "model"), 1, GL_FALSE, glm::value_ptr(lampModel));
        glUniformMatrix4fv(glGetUniformLocation(lampShader, "view"), 1, GL_FALSE, glm::value_ptr(view));
        glUniformMatrix4fv(glGetUniformLocation(lampShader, "projection"), 1, GL_FALSE, glm::value_ptr(projection));
        glBindVertexArray(vao);
        glDrawArrays(GL_TRIANGLES, 0, 36);

        glfwSwapBuffers(window);
        glfwPollEvents();
    }

    glDeleteTextures(1, &diffuseTex);
    glDeleteTextures(1, &specularTex);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteProgram(shader);
    glDeleteProgram(lampShader);
    glfwTerminate();
    return 0;
}
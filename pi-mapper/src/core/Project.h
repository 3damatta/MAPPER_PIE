#pragma once

#include "Surface.h"

#include <string>
#include <vector>

namespace pimapper {

struct Project {
    int version = 1;
    std::string name = "default";
    int canvasWidth = 1280;
    int canvasHeight = 720;
    TestPatternMode testPattern = TestPatternMode::Off;
    std::vector<Surface> surfaces;

    // Encontra superfície por ID (retorna nullptr se não existir).
    Surface* findSurface(const std::string& id) noexcept;
    const Surface* findSurface(const std::string& id) const noexcept;

    // Ordena superfícies por camada (menor camada desenhada primeiro).
    void sortByLayer();

    // Serializa e desserializa no formato JSON leve nativo do PiMapper.
    std::string toJson() const;
    static bool fromJson(const std::string& jsonText, Project& outProject, std::string* err = nullptr);

    // Importa o formato XML legado do ofxPiMapper (surfaces.xml).
    static bool fromLegacyXml(const std::string& xmlText, Project& outProject, std::string* err = nullptr);

    // Carrega de arquivo (detecta automaticamente .json ou .xml).
    static bool loadFromFile(const std::string& path, Project& outProject, std::string* err = nullptr);

    // Salva em arquivo JSON de forma atômica (.tmp -> rename).
    bool saveToFile(const std::string& path, std::string* err = nullptr) const;
};

} // namespace pimapper

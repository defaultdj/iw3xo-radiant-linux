#pragma once
#include "iw3xo/iwi.hpp"
#include "iw3xo/surfaces.hpp"
#include "iw3xo/text.hpp"
#include <QString>
#include <filesystem>
#include <memory>
#include <set>
#include <zip.h>
class QWidget;
namespace materials {
namespace fs = std::filesystem;
struct Images {
    fs::path root;
    std::vector<std::unique_ptr<zip_t, decltype(&zip_discard)>> archives;
    std::map<std::string, std::pair<zip_t *, zip_uint64_t>> index;

    explicit Images(fs::path dir) : root(std::move(dir)) {
        std::error_code ec;
        std::set<fs::path> files;
        for (fs::directory_iterator it(root / "main", ec); !ec && it != fs::directory_iterator{};
             it.increment(ec))
            if (it->path().extension() == ".iwd")
                files.insert(it->path());
        for (auto &f : files) {
            auto z = zip_open(f.c_str(), ZIP_RDONLY, nullptr);
            if (!z)
                continue;
            archives.emplace_back(z, zip_discard);
            auto count = zip_get_num_entries(z, 0);
            for (zip_int64_t i = 0; i < count; i++) {
                auto name = zip_get_name(z, i, 0);
                if (name && std::string_view(name).starts_with("images/"))
                    index[iw3xo::text::lowercase(name)] = {z, i};
            }
        }
    }
    iw3xo::iwi::Texture load(const std::string &material) {
        if (material.find_first_of("/\\") != std::string::npos || material == ".." || material == ".")
            throw std::runtime_error("bad material");
        auto image = iw3xo::surfaces::color_map(
            iw3xo::text::read_file((root / "raw/materials" / material).string()));
        if (image.empty() || image.find_first_of("/\\") != std::string::npos)
            throw std::runtime_error("missing color map");
        auto name = "images/" + image + ".iwi";
        if (fs::is_regular_file(root / "raw" / name))
            return iw3xo::iwi::read((root / "raw" / name).string());
        auto [z, i] = index.at(iw3xo::text::lowercase(name));
        zip_stat_t stat{};
        if (zip_stat_index(z, i, 0, &stat) || stat.size > 64 * 1024 * 1024)
            throw std::runtime_error("bad image size");
        std::unique_ptr<zip_file_t, decltype(&zip_fclose)> file(zip_fopen_index(z, i, 0), zip_fclose);
        std::string bytes(stat.size, '\0');
        if (!file || zip_fread(file.get(), bytes.data(), bytes.size()) != zip_int64_t(bytes.size()))
            throw std::runtime_error("bad IWD entry");
        return iw3xo::iwi::parse(bytes, name);
    }
};

QString choose(QWidget *parent, const QString &root, const QString &current);
} // namespace materials

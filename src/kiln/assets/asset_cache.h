#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <future>
#include <list>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "kiln/assets/clip.h"
#include "kiln/assets/copies.h"
#include "kiln/assets/grass.h"
#include "kiln/assets/model.h"
#include "kiln/assets/sky.h"
#include "kiln/core/background.h"
#include "kiln/core/result.h"

namespace kiln {

// Keeps the materials, images, models, sounds, and skies of a project in memory, and loads a file
// again when it changes. Images, models, and copies are loaded side by side.
class AssetCache {
public:
    struct LoadedModel {
        Model model;
        uint32_t first_mesh = 0;  // place of the first part in meshes()
        NumbersByName shapes;     // see Model::shapes
    };

    // For games that run in real time. Asking for the time of every file in every frame takes
    // milliseconds, above all on Windows.
    static constexpr std::chrono::milliseconds kRealTime{500};

    // Looks at most this often whether a file has changed. By default, it does whenever something
    // asks for the file.
    explicit AssetCache(std::filesystem::path root,
                        std::chrono::milliseconds check_every = std::chrono::milliseconds(0))
        : root_(std::move(root)), check_every_(check_every) {}

    // Whether whoever asks waits until a file is loaded, which is the default. If not, files that
    // take long are loaded in the background, and are null until then.
    void set_waits(bool waits) { waits_ = waits; }
    bool waits() const { return waits_; }
    // What stays in memory although nothing uses it.
    struct Kept {
        uint64_t bytes = uint64_t{1} << 30;
        // Whatever was used in this time does not count.
        std::chrono::milliseconds unused = std::chrono::seconds(10);
    };
    void set_kept(const Kept& kept) { kept_ = kept; }
    // Starts to look for things that are missing. Until finish(), nothing waits, but everything
    // that is asked for begins to load.
    void start();
    // Returns true if something was missing, and it is there now, so that it is worth asking again.
    // Always false if nobody waits. Also makes room: what has not been used for some time stays in
    // memory only up to a limit.
    bool finish();
    // How often something was asked for since start() that is still loading.
    size_t missing() const { return missing_; }

    // Paths are relative to the project. A file that breaks while the game runs keeps its last
    // working version, and the problem goes to take_messages.
    TexturedMaterial material(const std::string& path, Errors& errors);
    // A plain material with only this image.
    TexturedMaterial image(const std::string& path, Errors& errors);
    // Null if the file cannot be loaded. Valid until the next call with the same path.
    // With a rig, the mesh gets that skeleton, and the path of the rig belongs to the path.
    const LoadedModel* model(const std::string& path, const std::string& rig, Errors& errors);

    // Place of its mesh in meshes(), which can move with every new model.
    uint32_t grass(const GrassTuft& tuft);

    // Null if the file cannot be loaded. Relative to the entity.
    std::shared_ptr<const CopyTiles> copies(const std::string& path, Errors& errors);
    // What grows on a landscape. The image has how much there is of each layer, and can be empty.
    // The layer is counted from 0, and there are this many.
    std::shared_ptr<const CopyTiles> cover(const std::shared_ptr<const Terrain>& terrain,
                                           const std::string& weights, uint32_t layer,
                                           uint32_t layers, const CoverSettings& settings,
                                           Errors& errors);

    // Null if the file cannot be loaded.
    std::shared_ptr<const Clip> clip(const std::string& path, Errors& errors);

    // Null if the file cannot be loaded.
    std::shared_ptr<const Sky> sky(const std::string& path, bool separate_sun, Errors& errors);

    // Null if the file cannot be loaded.
    std::shared_ptr<const CustomShader> shader(const std::string& path, Errors& errors);

    // The parts of every loaded model, and tufts of grass. Only changes when there is a new one.
    const std::vector<std::shared_ptr<const Geometry>>& meshes() const { return meshes_; }

    std::vector<std::string> take_messages();

private:
    template <typename T>
    struct Entry {
        std::unique_ptr<T> value;
        std::filesystem::file_time_type time;
        std::chrono::steady_clock::time_point checked;
        std::chrono::steady_clock::time_point used;
        // The next version, if it is on its way.
        std::future<Result<T>> loading;
        Errors problems;     // of the last attempt, until there is a new result
        uint64_t round = 0;  // of the last attempt
    };

    // Returns true if the file must be loaded, because it is new or has changed.
    template <typename T>
    bool outdated(const std::string& path, Entry<T>& entry) const;
    std::shared_ptr<const Texture> texture(const std::string& path, TextureUse use, Errors& errors);
    // Loads the file in the background if needed. Returns true if there is a new version.
    template <typename T, typename Load>
    bool renew(const std::string& path, Entry<T>& entry, Load load, Errors& errors);
    void release_unused();
    // Loads the file if needed, and returns the newest version that worked, or null.
    template <typename T, typename Load>
    std::shared_ptr<const T> shared(const std::string& path, Entry<std::shared_ptr<const T>>& entry,
                                    Load load, Errors& errors);
    void report(const Errors& found, bool has_working_version, Errors& errors);
    void collect_meshes();

    std::filesystem::path root_;
    std::chrono::milliseconds check_every_;
    std::map<std::string, Entry<Material>> materials_;
    std::map<std::pair<std::string, TextureUse>, Entry<std::shared_ptr<const Texture>>> textures_;
    std::map<std::pair<std::string, std::string>, Entry<LoadedModel>> models_;  // and their rig
    std::map<std::string, Entry<Rig>> rigs_;
    struct TuftEntry {
        GrassTuft tuft;
        std::shared_ptr<const Geometry> mesh;
        std::chrono::steady_clock::time_point used;
        uint32_t place = 0;
    };
    std::list<TuftEntry> tufts_;
    std::map<std::string, Entry<std::shared_ptr<const CopyTiles>>> copies_;
    struct CoverEntry : Entry<std::shared_ptr<const CopyTiles>> {
        std::shared_ptr<const Terrain> terrain;
        std::string weights;
        uint32_t layer = 0;
        uint32_t layers = 0;
        CoverSettings settings;
    };
    std::list<CoverEntry> covers_;
    std::map<std::string, Entry<std::shared_ptr<const Clip>>> clips_;
    std::map<std::pair<std::string, bool>, Entry<std::shared_ptr<const Sky>>> skies_;
    std::map<std::string, Entry<std::shared_ptr<const CustomShader>>> shaders_;
    std::vector<std::shared_ptr<const Geometry>> meshes_;
    std::vector<std::string> messages_;
    std::chrono::steady_clock::time_point released_;
    Kept kept_;
    bool waits_ = true;
    bool collects_ = false;  // between start() and finish()
    size_t missing_ = 0;     // since start(), also newer versions
    size_t absent_ = 0;      // of these, the ones without an older version. Only ever grows
    uint64_t taken_ = 0;     // bytes that were done loading since start()
    uint64_t round_ = 1;     // counts the times that finish() returned false
    std::vector<std::function<void()>> waiting_;  // return when something missing is there
    Background background_;                       // the last one, because its work must end first
};

}  // namespace kiln

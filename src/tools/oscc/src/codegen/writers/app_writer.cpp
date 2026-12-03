#include <oscc/codegen/app_writer.h>

#include <shared/app_format.h>

#include <cstring>

namespace oscc::codegen {

    std::vector<uint8_t> AppWriter::write_app(const std::vector<uint8_t>& runtime_image) {
        std::vector<uint8_t> app;

        constexpr uint64_t overhead = sizeof(shared::app::Header) + sizeof(shared::app::SectionHeader);
        if (runtime_image.empty() || runtime_image.size() > UINT32_MAX - overhead) {
            return app;
        }

        const uint32_t header_size = sizeof(shared::app::Header);
        const uint32_t section_header_size = sizeof(shared::app::SectionHeader);
        const uint32_t code_offset = header_size + section_header_size;
        const uint32_t code_size = static_cast<uint32_t>(runtime_image.size());
        const uint32_t total_size = code_offset + code_size;

        app.resize(total_size, 0);

        // Write app header
        shared::app::Header header{};
        header.magic = shared::app::MAGIC;
        header.version = shared::app::VERSION;
        header.section_count = 1;
        header.entry_section = 0;
        header.entry_offset = 0;
        header.entry_function = 0;
        header.total_size = total_size;

        std::memcpy(app.data(), &header, header_size);

        // Write code section header
        shared::app::SectionHeader section{};
        section.type = static_cast<uint32_t>(shared::app::SectionType::Code);
        section.offset = code_offset;
        section.size = code_size;

        const char* section_name = "code";
        std::memcpy(section.name, section_name, 4);
        section.name[4] = '\0';

        std::memcpy(app.data() + header_size, &section, section_header_size);

        // Write runtime image as code section data
        std::memcpy(app.data() + code_offset, runtime_image.data(), code_size);

        return app;
    }

} // namespace oscc::codegen
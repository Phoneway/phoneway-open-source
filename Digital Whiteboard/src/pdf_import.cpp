#include "pdf_import.h"
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Data.Pdf.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace whiteboard {
std::vector<std::vector<unsigned char>> renderPdfPages(const std::filesystem::path &path) {
    struct Apartment {
        Apartment() { winrt::init_apartment(winrt::apartment_type::multi_threaded); }
        ~Apartment() { winrt::uninit_apartment(); }
    } apartment;
    try {
        using namespace winrt::Windows::Storage;
        using namespace winrt::Windows::Storage::Streams;
        using namespace winrt::Windows::Data::Pdf;
        auto file = StorageFile::GetFileFromPathAsync(std::filesystem::absolute(path).wstring()).get();
        auto document = PdfDocument::LoadFromFileAsync(file).get();
        if (!document.PageCount() || document.PageCount() > 20)
            throw std::runtime_error("Import a PDF of 1 to 20 pages per operation.");
        std::vector<std::vector<unsigned char>> images;
        uint64_t total = 0;
        for (uint32_t index = 0; index < document.PageCount(); ++index) {
            auto page = document.GetPage(index);
            auto size = page.Size();
            if (!std::isfinite(size.Width) || !std::isfinite(size.Height) || size.Width <= 0 ||
                size.Height <= 0)
                throw std::runtime_error("Invalid PDF page dimensions.");
            const double scale = std::min(1800.0 / size.Width, 1050.0 / size.Height);
            PdfPageRenderOptions options;
            options.DestinationWidth(static_cast<uint32_t>(std::max(1.0, std::round(size.Width * scale))));
            options.DestinationHeight(static_cast<uint32_t>(std::max(1.0, std::round(size.Height * scale))));
            options.BitmapEncoderId(winrt::Windows::Graphics::Imaging::BitmapEncoder::PngEncoderId());
            InMemoryRandomAccessStream stream;
            page.RenderToStreamAsync(stream, options).get();
            auto length = stream.Size();
            if (!length || length > 16 * 1024 * 1024 || length > 128ull * 1024 * 1024 - total)
                throw std::runtime_error("PDF render exceeds the import memory limit.");
            stream.Seek(0);
            DataReader reader(stream.GetInputStreamAt(0));
            if (reader.LoadAsync(static_cast<uint32_t>(length)).get() != length)
                throw std::runtime_error("Incomplete PDF page render.");
            std::vector<unsigned char> bytes(static_cast<size_t>(length));
            reader.ReadBytes(bytes);
            total += length;
            images.push_back(std::move(bytes));
            page.Close();
        }
        return images;
    } catch (const winrt::hresult_error &error) {
        throw std::runtime_error("Windows PDF import failed (HRESULT " +
                                 std::to_string(static_cast<int32_t>(error.code())) + ").");
    }
}
} // namespace whiteboard

#define NOMINMAX
#include "board.h"
#include "pdf_import.h"
#include <future>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace whiteboard;
namespace fs = std::filesystem;
int passed = 0, failed = 0;
void check(const char *id, bool condition) {
    std::cout << id << (condition ? " PASS\n" : " FAIL\n");
    condition ? ++passed : ++failed;
}
void invalid(const char *id, const auto &test) {
    bool error = false;
    try {
        test();
    } catch (const std::exception &) {
        error = true;
    }
    check(id, error);
}
std::string read(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
int main() {
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token = 0;
    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok)
        return 1;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    try {
        const auto root = fs::current_path() / "board_test_artifacts";
        fs::create_directories(root);
        Board board;
        check("WB-01 empty canvas", board.pageCount() == 1 && board.page().history.empty());
        board.begin(0x382598, 6, {100, 100});
        board.append({500, 100});
        board.append({500, 100});
        board.end();
        check("WB-02 stroke and deduplication",
              board.page().history.size() == 1 && board.page().history[0].points.size() == 2);
        board.begin(0xffffff, 24, {200, 100});
        board.append({300, 100});
        board.end();
        check("WB-03 eraser",
              board.page().history.back().color == 0xffffff && board.page().history.back().width == 24);
        board.undo();
        check("WB-04 undo", board.page().history.size() == 1 && board.page().redo.size() == 1);
        board.redo();
        check("WB-05 redo", board.page().history.size() == 2 && board.page().redo.empty());
        board.clear();
        check("WB-06 clear", board.page().history.back().clear);
        board.undo();
        check("WB-07 undo clear", !board.page().history.back().clear);
        board.begin(0x112233, 2, {200, 200});
        board.end();
        check("WB-08 new stroke resets redo", board.page().redo.empty());
        board.exportPng(root / "page.png");
        Gdiplus::Bitmap png((root / "page.png").c_str());
        Gdiplus::Color pixel;
        png.GetPixel(120, 100, &pixel);
        check("WB-09 PNG export and pixel", png.GetLastStatus() == Gdiplus::Ok && png.GetWidth() == 1800 &&
                                                png.GetHeight() == 1050 && pixel.GetR() == 0x38);
        png.GetPixel(250, 100, &pixel);
        check("WB-10 eraser rendered", pixel.GetR() == 255 && pixel.GetG() == 255 && pixel.GetB() == 255);
        board.addPage();
        board.begin(0xff0000, 50, {0, 0});
        board.append({1800, 1050});
        board.end();
        check("WB-11 multipage", board.pageCount() == 2 && board.index() == 1);
        board.setPage(0);
        check("WB-12 navigate", board.page().history.size() == 3);
        const auto document = root / "test.pwb";
        board.save(document);
        const auto loaded = Board::load(document);
        check("WB-13 save and reopen", loaded.pageCount() == 2 && loaded.index() == 0 &&
                                           loaded.page().history.size() == 3 &&
                                           loaded.page().history[0].points[1].x == 500);
        board.exportPdf(root / "pages.pdf");
        const auto pdf = read(root / "pages.pdf");
        check("WB-14 PDF pages and cross reference",
              pdf.starts_with("%PDF-1.4") && pdf.find("/Count 2") != std::string::npos &&
                  pdf.find("xref\n") != std::string::npos && pdf.ends_with("%%EOF\n"));
        invalid("WB-15 invalid coordinate", [&] { board.begin(0, 5, {-1, 0}); });
        invalid("WB-16 NaN", [&] { board.begin(0, 5, {std::numeric_limits<float>::quiet_NaN(), 2}); });
        invalid("WB-17 invalid thickness", [&] { board.begin(0, 0, {2, 2}); });
        invalid("WB-18 invalid page", [&] { board.setPage(100); });
        std::ofstream(root / "corrupt.pwb", std::ios::binary) << "PWB1";
        invalid("WB-19 truncated file", [&] { Board::load(root / "corrupt.pwb"); });
        std::ofstream(root / "bad.pwb", std::ios::binary) << "wrong";
        invalid("WB-20 invalid signature", [&] { Board::load(root / "bad.pwb"); });
        invalid("WB-21 invalid destination", [&] { board.save(root / "missing" / "file.pwb"); });
        board.clear();
        board.save(document);
        check("WB-22 atomic replacement", Board::load(document).page().history.back().clear);
        Board classroom;
        classroom.setBackground(0xf2f4ff, Pattern::Grid);
        classroom.addShape(Shape::Rectangle, 0x3850ad, 6, {100, 100}, {400, 400});
        check("WA-01 rectangle geometry", classroom.page().history.front().points.size() == 5 &&
                                              classroom.page().history.front().points.back().x == 100);
        classroom.addShape(Shape::Ellipse, 0x008080, 5, {500, 100}, {800, 400});
        check("WA-02 ellipse geometry", classroom.page().history.back().points.size() == 65);
        classroom.addShape(Shape::Arrow, 0x000000, 5, {100, 500}, {400, 500});
        check("WA-03 arrow geometry", classroom.page().history.back().points.size() == 5);
        classroom.begin(0xfff000, 50, {100, 650}, 100);
        classroom.append({400, 650});
        classroom.end();
        check("WA-04 translucent highlighter", classroom.page().history.back().opacity == 100);
        classroom.begin(0xffffff, 40, {250, 650}, 255, true);
        classroom.end();
        check("WA-05 background-aware eraser", classroom.page().history.back().erase);
        classroom.addAnnotation(L"Phoneway class notes", 0x182030, 28, {950, 100}, false);
        classroom.addAnnotation(L"Review Ohm's Law", 0x000000, 24, {950, 300}, true);
        check("WA-06 sticky text data",
              classroom.page().history.back().sticky &&
                  classroom.page().history.back().annotation == L"Review Ohm's Law");
        classroom.duplicatePage();
        check("WA-07 duplicate page", classroom.pageCount() == 2 && classroom.page().history.size() == 7 &&
                                          classroom.page().background == 0xf2f4ff);
        classroom.setBackground(0xffffff, Pattern::Ruled);
        classroom.movePage(-1);
        check("WA-08 reorder page", classroom.index() == 0 && classroom.page().pattern == Pattern::Ruled);
        classroom.setPage(1);
        const auto extended = root / "classroom.pwb";
        classroom.save(extended);
        const auto reopened = Board::load(extended);
        check("WA-09 new document style persistence",
              reopened.pageCount() == 2 && reopened.page().pattern == Pattern::Grid &&
                  reopened.page().history.back().sticky && reopened.page().history[3].opacity == 100 &&
                  reopened.page().history[4].erase);
        Board paper;
        for(auto style : {Pattern::Dots, Pattern::Isometric}) {
            paper.setBackground(0xffffff,style);
            paper.save(root/"patterns.pwb");
            auto loadedPaper=Board::load(root/"patterns.pwb");
            loadedPaper.exportPng(root/"patterns.png");
            Gdiplus::Bitmap image((root/"patterns.png").c_str());
            Gdiplus::Color sample;
            image.GetPixel(35,style==Pattern::Dots?35:50,&sample);
            check(style==Pattern::Dots?"WP-01 dotted paper":"WP-02 isometric paper",
                  loadedPaper.page().pattern==style && sample.GetRed()<255);
        }
        classroom.exportPng(root / "classroom.png");
        Gdiplus::Bitmap classImage((root / "classroom.png").c_str());
        Gdiplus::Color backgroundPixel, highlightPixel;
        classImage.GetPixel(250, 650, &backgroundPixel);
        classImage.GetPixel(150, 650, &highlightPixel);
        check("WA-10 background eraser and visible highlighter output", backgroundPixel.GetR() == 0xf2 &&
                                                                            highlightPixel.GetB() < 0xff &&
                                                                            classImage.GetWidth() == 1800);
        classroom.exportPdf(root / "classroom.pdf");
        auto advancedPdf = read(root / "classroom.pdf");
        check("WA-11 annotated multipage PDF image",
              advancedPdf.find("/Count 2") != std::string::npos &&
                  advancedPdf.find("/DCTDecode") != std::string::npos && advancedPdf.ends_with("%%EOF\n"));
        const auto legacy = root / "legacy.pwb";
        {
            std::ofstream old(legacy, std::ios::binary);
            old.write("PWB1", 4);
            uint32_t values[] = {1, 0, 1};
            old.write(reinterpret_cast<const char *>(values), sizeof(values));
            uint8_t flag = 0;
            uint32_t color = 0;
            float width = 6;
            uint32_t points = 1;
            float point[] = {100, 100};
            old.write(reinterpret_cast<const char *>(&flag), 1);
            old.write(reinterpret_cast<const char *>(&color), 4);
            old.write(reinterpret_cast<const char *>(&width), 4);
            old.write(reinterpret_cast<const char *>(&points), 4);
            old.write(reinterpret_cast<const char *>(point), 8);
        }
        auto old = Board::load(legacy);
        check("WA-12 PWB1 backwards compatibility", old.page().history.size() == 1 &&
                                                        old.page().background == 0xffffff &&
                                                        old.page().history[0].opacity == 255);
        invalid("WA-13 invalid background", [&] { classroom.setBackground(0xffffffff, Pattern::Grid); });
        invalid("WA-14 empty annotation", [&] { classroom.addAnnotation(L"", 0, 20, {10, 10}, false); });
        Board multimedia;
        multimedia.insertImage(root / "page.png", {100, 100}, 900, 600);
        check("WA-15 insert actual PNG", multimedia.page().history.size() == 1 &&
                                             multimedia.page().history[0].image &&
                                             multimedia.page().history[0].image->bitmap->GetWidth() == 1800);
        multimedia.save(root / "multimedia.pwb");
        auto reopenedImage = Board::load(root / "multimedia.pwb");
        check("WA-16 embedded image persistence",
              reopenedImage.page().history[0].image &&
                  reopenedImage.page().history[0].image->bytes == multimedia.page().history[0].image->bytes);
        auto pdfPages =
            std::async(std::launch::async, [&] { return renderPdfPages(root / "pages.pdf"); }).get();
        check("WA-17 native PDF rendering",
              pdfPages.size() == 2 && !pdfPages[0].empty() && !pdfPages[1].empty());
        Board imported;
        imported.insertImageBytes(std::move(pdfPages[0]), {0, 0}, Width, Height);
        imported.addPage();
        imported.insertImageBytes(std::move(pdfPages[1]), {0, 0}, Width, Height);
        imported.addAnnotation(L"PDF annotation", 0, 30, {200, 200}, false);
        imported.save(root / "imported.pwb");
        auto importedDoc = Board::load(root / "imported.pwb");
        check("WA-18 imported pages and annotation reopen",
              importedDoc.pageCount() == 2 && importedDoc.page().history.front().image &&
                  importedDoc.page().history.back().annotation == L"PDF annotation");
        imported.exportPdf(root / "annotated.pdf");
        auto outputPdf = read(root / "annotated.pdf");
        check("WA-19 annotated PDF export", outputPdf.find("/Count 2") != std::string::npos &&
                                                outputPdf.find("/DCTDecode") != std::string::npos);
        invalid("WA-20 corrupt image rejected",
                [&] { multimedia.insertImageBytes({1, 2, 3}, {0, 0}, 100, 100); });
        Board edit;
        edit.addShape(Shape::Line,0x123456,6,{100,100},{300,100});
        check("WX-01 hit test",edit.hitVector({200,101})==std::optional<size_t>{0}&&!edit.hitVector({900,900}));
        edit.transformVector(0,{100,150},1,0);
        check("WX-02 move vector",edit.visibleVector(0).points[0].x==200&&edit.visibleVector(0).points[0].y==250);
        edit.transformVector(0,{0,0},2,0);
        check("WX-03 resize vector",edit.visibleVector(0).points[0].x==100&&edit.visibleVector(0).width==12);
        edit.transformVector(0,{0,0},1,3.14159265358979323846f/2);
        auto point=edit.visibleVector(0).points[0];
        check("WX-04 rotate vector",std::abs(point.x-300)<0.01f&&std::abs(point.y-50)<0.01f);
        edit.undo();check("WX-05 undo transform",edit.visibleVector(0).points[0].x==100);
        edit.redo();check("WX-06 redo transform",std::abs(edit.visibleVector(0).points[0].x-300)<0.01f);
        edit.save(root/"edited.pwb");auto reopenedEdit=Board::load(root/"edited.pwb");
        check("WX-07 edit records persisted",std::abs(reopenedEdit.visibleVector(0).points[0].x-300)<0.01f);
        invalid("WX-08 out-of-page transform",[&]{edit.transformVector(0,{2000,0},1,0);});
        edit.clear();check("WX-09 clear hides edited shape",!edit.hitVector({300,150}));
        edit.undo();check("WX-10 undo clear restores edited shape",edit.hitVector({300,150})==std::optional<size_t>{0});
        Board compass;compass.addCompass(0,3,{500,500},{600,500});
        check("WX-11 compass radius",compass.page().history.back().points.size()==65&&
          std::abs(compass.page().history.back().points.front().x-600)<0.01f);
        invalid("WX-12 compass clipping rejected",[&]{compass.addCompass(0,3,{10,10},{100,100});});
        Board red;red.setBackground(0xff0000,Pattern::Plain);red.exportPng(root/"red.png");
        Board editedImage;editedImage.insertImage(root/"red.png",{300,300},300,200);
        check("WY-01 image selection",editedImage.hitVector({450,380})==std::optional<size_t>{0});
        editedImage.transformVector(0,{0,0},1,3.14159265358979323846f/2);
        editedImage.exportPng(root/"rotated-image.png");
        Gdiplus::Bitmap rotated((root/"rotated-image.png").c_str());
        Gdiplus::Color redPixel,whitePixel;rotated.GetPixel(450,270,&redPixel);rotated.GetPixel(320,388,&whitePixel);
        check("WY-02 rotated image rendered at expected pixels",redPixel.GetR()>240&&redPixel.GetG()<10&&whitePixel.GetG()>240);
        editedImage.transformVector(0,{100,50},.5f,0);
        check("WY-03 image move and scale",std::abs(editedImage.visibleVector(0).points[0].x-475)<1&&
              editedImage.hitVector({550,437})==std::optional<size_t>{0});
        editedImage.save(root/"image-edit.pwb");auto restoredImage=Board::load(root/"image-edit.pwb");
        check("WY-04 image edit persistence",restoredImage.visibleVector(0).image&&
              std::abs(restoredImage.visibleVector(0).rotation-3.14159265358979323846f/2)<.01f);
        restoredImage.undo();check("WY-05 image transform undo",std::abs(restoredImage.visibleVector(0).points[0].x-300)<.01f);
        Board note;note.addAnnotation(L"Teaching note",0x443388,24,{400,400},true);
        check("WY-06 sticky note selection",note.hitVector({500,450})==std::optional<size_t>{0});
        note.transformVector(0,{100,50},.75f,.3f);
        check("WY-07 sticky note move scale rotate",std::abs(note.visibleVector(0).boxWidth-270)<.01f&&
              std::abs(note.visibleVector(0).rotation-.3f)<.01f);
        note.save(root/"note-edit.pwb");auto restoredNote=Board::load(root/"note-edit.pwb");
        check("WY-08 annotation transform reopened",restoredNote.visibleVector(0).annotation==L"Teaching note"&&
              std::abs(restoredNote.visibleVector(0).rotation-.3f)<.01f);
        const auto previous=std::filesystem::path(__FILE__).parent_path()/"fixtures"/"edited-pwb4.pwb";
        auto previousBoard=Board::load(previous);
        check("WY-09 PWB4 edit document compatibility",std::abs(previousBoard.visibleVector(0).points[0].x-300)<.01f);
        check("WC-01 classroom add",teachingCalculation(2.5,3.5,0)==6);
        check("WC-02 classroom subtract",teachingCalculation(4,7,1)==-3);
        check("WC-03 classroom multiply",teachingCalculation(2.5,4,2)==10);
        check("WC-04 classroom divide",teachingCalculation(9,4,3)==2.25);
        invalid("WC-05 divide by zero",[&]{teachingCalculation(5,0,3);});
        invalid("WC-06 non-finite arithmetic",[&]{teachingCalculation(1e308,1e308,2);});
        HDC fixtureDC=CreateCompatibleDC(nullptr);
        BITMAPINFO fixtureInfo{};fixtureInfo.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        fixtureInfo.bmiHeader.biWidth=100;fixtureInfo.bmiHeader.biHeight=-60;fixtureInfo.bmiHeader.biPlanes=1;fixtureInfo.bmiHeader.biBitCount=32;fixtureInfo.bmiHeader.biCompression=BI_RGB;
        void* fixturePixels=nullptr;auto fixtureBitmap=CreateDIBSection(fixtureDC,&fixtureInfo,DIB_RGB_COLORS,&fixturePixels,nullptr,0);
        auto previousBitmap=SelectObject(fixtureDC,fixtureBitmap);
        RECT fixtureArea{0,0,100,60};HBRUSH fixtureColor=CreateSolidBrush(RGB(20,120,240));FillRect(fixtureDC,&fixtureArea,fixtureColor);GdiFlush();
        auto captured=captureImage(fixtureDC,fixtureArea);
        SelectObject(fixtureDC,previousBitmap);DeleteObject(fixtureColor);DeleteObject(fixtureBitmap);DeleteDC(fixtureDC);
        Board fixtureBoard;fixtureBoard.insertImageBytes(std::move(captured),{0,0},100,60);
        Gdiplus::Color actualCapture;fixtureBoard.page().history.front().image->bitmap->GetPixel(50,30,&actualCapture);
        check("WC-07 native capture fixture pixel",actualCapture.GetR()==20&&actualCapture.GetG()==120&&actualCapture.GetB()==240);
        invalid("WC-08 invalid capture region",[&]{captureImage(nullptr,{0,0,100,100});});
        Board layers;
        layers.addShape(Shape::Line,0xff0000,20,{100,100},{500,100});
        layers.addShape(Shape::Line,0x0000ff,20,{100,100},{500,100});
        check("WL-01 top layer selection",layers.hitVector({300,100})==std::optional<size_t>{1});
        layers.arrangeObject(0,true);
        layers.exportPng(root/"layer-front.png");Gdiplus::Bitmap layered((root/"layer-front.png").c_str());
        Gdiplus::Color frontPixel;layered.GetPixel(300,100,&frontPixel);
        check("WL-02 bring front actual pixel",layers.hitVector({300,100})==std::optional<size_t>{0}&&frontPixel.GetR()>240&&frontPixel.GetB()<10);
        layers.undo();check("WL-03 layer undo",layers.hitVector({300,100})==std::optional<size_t>{1});
        layers.redo();check("WL-04 layer redo",layers.hitVector({300,100})==std::optional<size_t>{0});
        layers.arrangeObject(0,false);layers.save(root/"layers.pwb");auto reopenedLayers=Board::load(root/"layers.pwb");
        check("WL-05 layer ordering restored",reopenedLayers.hitVector({300,100})==std::optional<size_t>{1});
        const auto previous5=std::filesystem::path(__FILE__).parent_path()/"fixtures"/"edited-pwb5.pwb";
        auto previous5Board=Board::load(previous5);
        check("WL-06 PWB5 backward compatibility",std::abs(previous5Board.visibleVector(0).points[0].x-300)<.01f);
    } catch (const std::exception &exception) {
        std::cerr << exception.what() << '\n';
        ++failed;
    }
    CoUninitialize();
    Gdiplus::GdiplusShutdown(token);
    std::cout << passed << " passed, " << failed << " failed\n";
    return failed ? 1 : 0;
}

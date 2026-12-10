#include "sgm/analysis/detail/c_svg_chart.hpp"

#include <cmath>
#include <cstddef>
#include <sstream>
#include <string>
#include <vector>

#include "sgm/analysis/detail/c_text_util.hpp"

namespace sgm {
namespace analysis {
namespace detail {
namespace {

const double kPi = 3.14159265358979323846;
const int kCanvasWidth = 720;
const int kCanvasHeight = 480;
const int kCenterX = 250;
const int kCenterY = 250;
const int kRadius = 140;

const char* bandColor(std::size_t index) {
    static const char* colors[5] = {"#4e79a7", "#59a14f", "#f28e2b", "#e15759", "#9c755f"};
    return colors[index < 5 ? index : 4];
}

double pointX(double angleDegrees) {
    return kCenterX + kRadius * std::cos(angleDegrees * kPi / 180.0);
}

double pointY(double angleDegrees) {
    return kCenterY + kRadius * std::sin(angleDegrees * kPi / 180.0);
}

std::string percentText(std::size_t count, std::size_t total) {
    if (total == 0) {
        return "0.0%";
    }
    return formatFixed(100.0 * static_cast<double>(count) / static_cast<double>(total), 1) + "%";
}

std::string header(const std::string& title, const std::string& subtitle) {
    std::ostringstream svg;
    svg << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    svg << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << kCanvasWidth << "\" height=\""
        << kCanvasHeight << "\" viewBox=\"0 0 " << kCanvasWidth << ' ' << kCanvasHeight << "\">\n";
    svg << "<rect width=\"100%\" height=\"100%\" fill=\"#ffffff\"/>\n";
    svg << "<text x=\"24\" y=\"38\" font-family=\"sans-serif\" font-size=\"20\" font-weight=\"bold\">"
        << escapeXml(title) << "</text>\n";
    svg << "<text x=\"24\" y=\"62\" font-family=\"sans-serif\" font-size=\"13\" fill=\"#555555\">"
        << escapeXml(subtitle) << "</text>\n";
    return svg.str();
}

std::string footer(const SubjectStatistics& statistics, const std::string& generatedAt) {
    std::ostringstream svg;
    std::vector<std::string> lines;
    lines.push_back("生成时间：" + generatedAt);
    lines.push_back("应统计人数：" + formatFixed(static_cast<double>(statistics.studentCount), 0) +
                    "    已录：" + formatFixed(static_cast<double>(statistics.recordedCount), 0) +
                    "    未录：" + formatFixed(static_cast<double>(statistics.missingCount), 0));
    int y = kCanvasHeight - 54;
    for (std::size_t index = 0; index < lines.size(); ++index) {
        svg << "<text x=\"24\" y=\"" << (y + static_cast<int>(index) * 20)
            << "\" font-family=\"sans-serif\" font-size=\"12\" fill=\"#666666\">" << escapeXml(lines[index])
            << "</text>\n";
    }
    return svg.str();
}

}  // namespace

std::string bandLabel(std::size_t index) {
    static const char* labels[5] = {"0-59", "60-69", "70-79", "80-89", "90-100"};
    return labels[index < 5 ? index : 4];
}

std::string buildPieChartSvg(const SubjectStatistics& statistics, const std::string& className,
                             const std::string& courseName, const std::string& generatedAt) {
    std::ostringstream svg;
    svg << header(courseName + " 成绩分布饼图", "班级 " + className + " · 共 " +
                                                     formatFixed(static_cast<double>(statistics.recordedCount), 0) +
                                                     " 条已录成绩");

    if (statistics.recordedCount == 0) {
        svg << "<text x=\"" << kCenterX << "\" y=\"" << kCenterY
            << "\" text-anchor=\"middle\" font-family=\"sans-serif\" font-size=\"18\" fill=\"#888888\">"
               "暂无已录入成绩</text>\n";
    } else {
        const double total = static_cast<double>(statistics.recordedCount);
        double angle = -90.0;
        std::size_t drawn = 0;
        for (std::size_t index = 0; index < statistics.bands.size(); ++index) {
            const std::size_t count = statistics.bands[index].count;
            if (count == 0) {
                continue;
            }
            ++drawn;
            if (drawn == 1 && count == statistics.recordedCount) {
                svg << "<circle cx=\"" << kCenterX << "\" cy=\"" << kCenterY << "\" r=\"" << kRadius
                    << "\" fill=\"" << bandColor(index) << "\"/>\n";
                break;
            }
            const double sweep = 360.0 * static_cast<double>(count) / total;
            const double start = angle;
            const double end = angle + sweep;
            const int largeArc = sweep > 180.0 ? 1 : 0;
            svg << "<path d=\"M " << kCenterX << ' ' << kCenterY << " L " << formatFixed(pointX(start), 2) << ' '
                << formatFixed(pointY(start), 2) << " A " << kRadius << ' ' << kRadius << " 0 " << largeArc
                << " 1 " << formatFixed(pointX(end), 2) << ' ' << formatFixed(pointY(end), 2)
                << " Z\" fill=\"" << bandColor(index) << "\" stroke=\"#ffffff\" stroke-width=\"1\"/>\n";
            angle = end;
        }
    }

    int legendY = 120;
    for (std::size_t index = 0; index < statistics.bands.size(); ++index) {
        const std::size_t count = statistics.bands[index].count;
        svg << "<rect x=\"440\" y=\"" << legendY << "\" width=\"14\" height=\"14\" fill=\"" << bandColor(index)
            << "\"/>\n";
        svg << "<text x=\"464\" y=\"" << (legendY + 12)
            << "\" font-family=\"sans-serif\" font-size=\"14\">" << escapeXml(bandLabel(index) + " 分：" +
                                                                                formatFixed(static_cast<double>(count), 0) +
                                                                                " 人（" +
                                                                                percentText(count, statistics.recordedCount) +
                                                                                "）")
            << "</text>\n";
        legendY += 30;
    }
    if (statistics.missingCount > 0) {
        svg << "<text x=\"440\" y=\"" << (legendY + 6)
            << "\" font-family=\"sans-serif\" font-size=\"13\" fill=\"#a05000\">"
            << escapeXml("未录入：" + formatFixed(static_cast<double>(statistics.missingCount), 0) + " 人")
            << "</text>\n";
    }

    svg << footer(statistics, generatedAt);
    svg << "</svg>\n";
    return svg.str();
}

std::string buildBarChartSvg(const SubjectStatistics& statistics, const std::string& className,
                             const std::string& courseName, const std::string& generatedAt) {
    std::ostringstream svg;
    svg << header(courseName + " 分数段柱状图", "班级 " + className + " · 共 " +
                                                     formatFixed(static_cast<double>(statistics.recordedCount), 0) +
                                                     " 条已录成绩");

    const int baseline = 350;
    const int chartHeight = 230;
    const int barWidth = 70;
    const int gap = 30;
    const int left = 110;

    std::size_t peak = 0;
    for (std::size_t index = 0; index < statistics.bands.size(); ++index) {
        peak = peak > statistics.bands[index].count ? peak : statistics.bands[index].count;
    }

    svg << "<line x1=\"" << left << "\" y1=\"" << baseline << "\" x2=\"" << (kCanvasWidth - 40) << "\" y2=\""
        << baseline << "\" stroke=\"#999999\" stroke-width=\"1\"/>\n";

    if (statistics.recordedCount == 0) {
        svg << "<text x=\"" << kCenterX << "\" y=\"" << (baseline - 60)
            << "\" text-anchor=\"middle\" font-family=\"sans-serif\" font-size=\"18\" fill=\"#888888\">"
               "暂无已录入成绩</text>\n";
    } else {
        for (std::size_t index = 0; index < statistics.bands.size(); ++index) {
            const std::size_t count = statistics.bands[index].count;
            const int height = peak == 0 ? 0
                                         : static_cast<int>(chartHeight * static_cast<double>(count) /
                                                            static_cast<double>(peak));
            const int x = left + static_cast<int>(index) * (barWidth + gap);
            const int y = baseline - height;
            svg << "<rect x=\"" << x << "\" y=\"" << y << "\" width=\"" << barWidth << "\" height=\"" << height
                << "\" fill=\"" << bandColor(index) << "\"/>\n";
            svg << "<text x=\"" << (x + barWidth / 2) << "\" y=\"" << (y - 8)
                << "\" text-anchor=\"middle\" font-family=\"sans-serif\" font-size=\"13\">"
                << escapeXml(formatFixed(static_cast<double>(count), 0) + " 人") << "</text>\n";
            svg << "<text x=\"" << (x + barWidth / 2) << "\" y=\"" << (baseline + 20)
                << "\" text-anchor=\"middle\" font-family=\"sans-serif\" font-size=\"13\">"
                << escapeXml(bandLabel(index)) << "</text>\n";
            svg << "<text x=\"" << (x + barWidth / 2) << "\" y=\"" << (baseline + 38)
                << "\" text-anchor=\"middle\" font-family=\"sans-serif\" font-size=\"11\" fill=\"#666666\">"
                << escapeXml(percentText(count, statistics.recordedCount)) << "</text>\n";
        }
    }

    svg << footer(statistics, generatedAt);
    svg << "</svg>\n";
    return svg.str();
}

}  // namespace detail
}  // namespace analysis
}  // namespace sgm


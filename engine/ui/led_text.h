#pragma once

#include "engine/ui/world_text.h"
#include <array>

namespace metroplex::ui {

// Integer-cell glyphs for small physical LED panels. This is deliberately
// separate from printed world signs and the UI atlas's 64-pixel typography.
struct LedTextRun { int x=0, y=0, width=0, height=0; };
struct LedTextShape {
    std::vector<LedTextRun> runs;
    int width=0, height=0, em=0;
    bool truncated=false;
};

class LedTextShapeCache final {
public:
    static constexpr int max_columns=512, max_rows=40, minimum_em=16;
    static constexpr std::size_t max_labels=64U, max_runs=16384U;

    const LedTextShape& shape(UiFontSystem& font, std::string_view label, int columns, int rows) {
        columns=std::clamp(columns,0,max_columns);rows=std::clamp(rows,0,max_rows);
        const auto atlas=font.atlas();
        if(atlas_!=atlas) { entries_.clear();retained_runs_=0;atlas_=atlas; }
        auto scalars=utf8_to_codepoints(label.substr(0U,132U));
        bool clipped=scalars.size()>32U;
        if(clipped) {scalars.resize(31U);scalars.push_back(0x2026U);}
        const auto text=codepoints_to_utf8(scalars);
        const auto key=std::to_string(columns)+":"+std::to_string(rows)+":"+text;
        for(auto& entry:entries_)if(entry.key==key) {entry.age=++age_;return entry.value;}
        scratch_={};
        if(columns<minimum_em || rows<minimum_em || scalars.empty())return scratch_;
        font.ensure_text(text);font.ensure_text("…");
        std::unordered_map<std::uint32_t,WorldTextShape> glyphs;
        double low=std::numeric_limits<double>::max(),high=-low;
        const auto collect=[&](std::uint32_t cp) {
            if(glyphs.contains(cp))return;
            const auto one=codepoints_to_utf8(std::span<const std::uint32_t>(&cp,1U));
            const auto& value=source_.shape(font,one,WorldTextDetail::Fine);
            for(const auto& run:value.runs) {low=std::min(low,run.y);high=std::max(high,run.y+run.height);}
            glyphs.emplace(cp,value);
        };
        for(const auto cp:scalars)collect(cp);
        collect(0x2026U);
        if(!(high>low))return scratch_;
        // Installed primary and Japanese fallback faces can have different
        // ascenders. Fit actual ink bounds on one shared baseline; assuming
        // descent + ink fits a 64-unit em clips the tops of Japanese glyphs.
        const double source_height=high-low;
        const auto advance=[&](std::uint32_t cp,int em) {
            return std::max(1,static_cast<int>(std::lround(glyphs.at(cp).width*em/source_height)));
        };
        const auto horizontal_bounds=[&](int em) {
            int pen=0;double left=0.,right=0.;const double scale=em/source_height;
            for(const auto cp:scalars) {
                for(const auto& run:glyphs.at(cp).runs) {
                    left=std::min(left,pen+run.x*scale);
                    right=std::max(right,pen+(run.x+run.width)*scale);
                }
                pen+=advance(cp,em);
            }
            return std::array<int,2>{static_cast<int>(std::floor(left)),
                std::max(pen,static_cast<int>(std::ceil(right)))};
        };
        const auto text_width=[&](int em) {
            const auto bounds=horizontal_bounds(em);return bounds[1]-bounds[0];
        };
        int em=std::min(rows,32);
        while(em>minimum_em && text_width(em)>columns)--em;
        if(text_width(em)>columns) {
            const int ellipsis=advance(0x2026U,em);
            int width=0;std::size_t keep=0;
            while(keep<scalars.size() && width+advance(scalars[keep],em)+ellipsis<=columns)
                width+=advance(scalars[keep++],em);
            scalars.resize(keep);scalars.push_back(0x2026U);clipped=true;
            while(scalars.size()>1U && text_width(em)>columns)scalars.erase(scalars.end()-2);
        }
        const int width=text_width(em);
        if(width>columns)return scratch_;
        scratch_.width=width;scratch_.height=em;scratch_.em=em;scratch_.truncated=clipped;
        // Coverage is integrated over cells, not point-sampled: thin Japanese
        // strokes survive reduction. Each glyph starts at an integer column,
        // shares one baseline, and never changes the panel's physical pitch.
        std::vector<float> coverage(static_cast<std::size_t>(width*em),0.F);
        int pen=-horizontal_bounds(em)[0];
        const double scale=em/source_height;
        const double baseline=-low*scale;
        for(const auto cp:scalars) {
            const auto& glyph=glyphs.at(cp);
            for(const auto& run:glyph.runs) {
                const double left=pen+run.x*scale,right=left+run.width*scale;
                const double bottom=baseline+run.y*scale,top=bottom+run.height*scale;
                const int x0=std::max(0,static_cast<int>(std::floor(left)));
                const int x1=std::min(width,static_cast<int>(std::ceil(right)));
                const int y0=std::max(0,static_cast<int>(std::floor(bottom)));
                const int y1=std::min(em,static_cast<int>(std::ceil(top)));
                for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x)
                    coverage[static_cast<std::size_t>(y*width+x)]+=static_cast<float>(
                        std::max(0.,std::min(right,x+1.)-std::max(left,double(x)))*
                        std::max(0.,std::min(top,y+1.)-std::max(bottom,double(y))));
            }
            pen+=advance(cp,em);
        }
        // One quad per merged rectangular run, not one quad/cube per diode.
        std::vector<std::size_t> previous,current;
        for(int y=0;y<em;++y) {
            current.clear();std::size_t p=0;
            for(int x=0;x<width;) {
                if(coverage[static_cast<std::size_t>(y*width+x)]<.28F) {++x;continue;}
                const int begin=x;
                do {++x;}while(x<width&&coverage[static_cast<std::size_t>(y*width+x)]>=.28F);
                while(p<previous.size()&&scratch_.runs[previous[p]].x<begin)++p;
                if(p<previous.size()) {
                    auto& run=scratch_.runs[previous[p]];
                    if(run.x==begin&&run.width==x-begin&&run.y+run.height==y) {
                        ++run.height;current.push_back(previous[p]);continue;
                    }
                }
                current.push_back(scratch_.runs.size());scratch_.runs.push_back({begin,y,x-begin,1});
            }
            previous.swap(current);
        }
        if(scratch_.runs.size()>max_runs)return scratch_;
        while(!entries_.empty() && (entries_.size()>=max_labels || retained_runs_+scratch_.runs.size()>max_runs)) {
            const auto oldest=std::min_element(entries_.begin(),entries_.end(),[](const auto& a,const auto& b){return a.age<b.age;});
            retained_runs_-=oldest->value.runs.size();entries_.erase(oldest);
        }
        retained_runs_+=scratch_.runs.size();entries_.push_back({key,std::move(scratch_),++age_});
        return entries_.back().value;
    }
    [[nodiscard]] std::size_t retained_runs() const {return retained_runs_;}
    [[nodiscard]] std::size_t retained_labels() const {return entries_.size();}
private:
    struct Entry {std::string key;LedTextShape value;std::size_t age=0;};
    WorldTextShapeCache source_;
    std::shared_ptr<const UiFontAtlas> atlas_;
    std::vector<Entry> entries_;
    LedTextShape scratch_;
    std::size_t age_=0,retained_runs_=0;
};

} // namespace metroplex::ui

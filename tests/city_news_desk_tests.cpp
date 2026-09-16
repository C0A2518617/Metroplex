#include "engine/ui/advisor_news.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <map>

#define CHECK(x) do { if(!(x)){std::cerr<<"line "<<__LINE__<<": "<<#x<<'\n';return 1;} } while(false)
using namespace metroplex::ui;
static const NewsItem* story(const NewsFeed& feed,std::string_view key) {
    const auto h=feed.history();const auto found=std::find_if(h.rbegin(),h.rend(),[&](const auto& s){return s.related_issue_key==key;});
    return found==h.rend()?nullptr:&*found;
}
static double fact(const NewsItem& item,std::string_view key) {
    for(const auto& [k,v]:item.facts) if(k==key)return v;
    return std::numeric_limits<double>::quiet_NaN();
}
int main() {
    NewsInputs in{};in.city_desk_enabled=true;in.journal_enabled=true;in.population=100000;
    in.rail_service_count=1;in.rail_ridership=1000;in.employment=30000;
    in.facts={{"railLoad",.8},{"housingPrice",100},{"air",.3},{"noise",.4},{"waterQuality",.8}};
    NewsFeed feed; (void)feed.evaluate(0,in);
    CHECK(story(feed,"desk.city")); CHECK(story(feed,"column.environment.crows"));
    CHECK(story(feed,"column.environment.crows")->summary_ja.find("計測していない")!=std::string::npos);
    const auto count=feed.history().size();for(int n=0;n<30;++n)(void)feed.evaluate(0,in);
    CHECK(feed.history().size()==count); CHECK(!story(feed,"desk.rail.annual"));
    for(std::uint64_t month=1;month<12;++month) {in.fiscal_period=month;(void)feed.evaluate(month*100,in);}
    CHECK(!story(feed,"desk.rail.annual"));
    in.fiscal_period=12;in.facts[0].second=.832;in.facts[1].second=120;(void)feed.evaluate(1200,in);
    const auto annual=story(feed,"desk.rail.annual");CHECK(annual);
    CHECK(annual->headline_ja.find("4.0%")!=std::string::npos);
    CHECK(std::abs(fact(*annual,"railLoadYearChange")-.04)<1e-9);
    CHECK(fact(*annual,"railLoadPreviousYear")==.8);
    const auto frozen=*annual;in.facts[0].second=9;(void)feed.evaluate(1201,in);
    CHECK(story(feed,"desk.rail.annual")->facts==frozen.facts);
    CHECK(story(feed,"desk.rail.annual")->summary==frozen.summary);
    for(std::uint64_t month=13;month<=18;++month) {in.fiscal_period=month;(void)feed.evaluate(month*100,in);}
    CHECK(story(feed,"column.housing.price"));
    std::map<std::string,std::uint64_t> last;
    for(const auto& s:feed.history())if(s.related_issue_key.starts_with("column.")) {
        const auto period=static_cast<std::uint64_t>(fact(s,"fiscalPeriod"));
        if(last.contains(s.related_issue_key)) CHECK(period-last[s.related_issue_key]>=6);
        last[s.related_issue_key]=period;
        CHECK(!s.headline_ja.empty()&&!s.summary_ja.empty());
    }
    NewsFeed skipped;in.fiscal_period=0;(void)skipped.evaluate(0,in);
    in.fiscal_period=25;(void)skipped.evaluate(2500,in);CHECK(!story(skipped,"desk.rail.annual"));
    NewsFeed zero;in.fiscal_period=0;in.facts[0].second=0;(void)zero.evaluate(0,in);
    in.fiscal_period=12;in.facts[0].second=1;(void)zero.evaluate(1200,in);CHECK(!story(zero,"desk.rail.annual"));
    NewsFeed no_data;in.facts.clear();in.fiscal_period=0;(void)no_data.evaluate(0,in);
    in.fiscal_period=12;(void)no_data.evaluate(1200,in);CHECK(!story(no_data,"desk.rail.annual"));
    NewsFeed bounded(16,10),deterministic(16,10);
    for(std::uint64_t month=0;month<120;++month) {
        in.fiscal_period=month;(void)bounded.evaluate(month*100,in);(void)deterministic.evaluate(month*100,in);
        CHECK(bounded.history().size()<=16);CHECK(bounded.history().size()==deterministic.history().size());
        for(std::size_t i=0;i<bounded.history().size();++i)CHECK(bounded.history()[i].headline==deterministic.history()[i].headline);
    }
    NewsFeed reset;in.fiscal_period=90;(void)reset.evaluate(9000,in);CHECK(!story(reset,"desk.rail.annual"));
    std::cout<<"City desk: monthly pacing, 12-month comparison, frozen evidence, satire cooldown, missing/zero baseline, reset and bounded determinism passed\n";
}

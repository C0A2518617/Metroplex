#include "engine/ui/advisor_news.h"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <sstream>

namespace metroplex::ui {
namespace {
double observation(const std::vector<std::pair<std::string,double>>& facts,std::string_view key) {
    const auto found=std::find_if(facts.begin(),facts.end(),[&](const auto& f){return f.first==key;});
    return found==facts.end() ? std::numeric_limits<double>::quiet_NaN() : found->second;
}
std::string number(double v) { std::ostringstream out;out<<std::fixed<<std::setprecision(1)<<v;return out.str(); }
struct Story { bool eligible; const char* key; NewsCategory category; const char* ja; const char* en; const char* body_ja; const char* body_en; };
}

void NewsFeed::city_desk(std::uint64_t tick,const NewsInputs& in) {
    // One observation per visited accounting month. Do not fabricate missing
    // months on a clock jump, or turn each paused UI refresh into a newspaper.
    if(!desk_observations_.empty() && in.fiscal_period<=desk_observations_.back().period) return;
    const auto raw=current_facts_;
    const auto value=[&](std::string_view key){return observation(current_facts_,key);};
    if(in.fiscal_period>=12) {
        const auto prior=std::find_if(desk_observations_.begin(),desk_observations_.end(),[&](const auto& sample){return sample.period==in.fiscal_period-12;});
        if(prior!=desk_observations_.end()) for(const auto key:{"railLoad","housingPrice","population","air","noise","railTrips"}) {
            const double before=observation(prior->facts,key),now=value(key);
            if(!std::isfinite(before)||!std::isfinite(now)||before<=1e-9) continue;
            current_facts_.emplace_back(std::string(key)+"PreviousYear",before);
            current_facts_.emplace_back(std::string(key)+"YearChange",(now-before)/before);
        }
    }
    const auto report=[&](const Story& s) {
        publish_report(tick,s.key,s.category,s.en,s.body_en,s.ja,s.body_ja);
    };
    if(desk_observations_.empty()) {
        report({true,"desk.city",NewsCategory::General,"本紙、市役所に常駐。数字と街の声をお届けします。","City desk opens. Numbers first, street gossip second.",
            "市政取材を開始しました。統計記事は発行時点の都市データを掲載します。風刺コラムの住民・団体・出来事は演出です。前年同月の記録が揃うまでは、前年比を捏造しない方針です。",
            "Our city desk is open. Reports retain the city's observations at publication. People, organizations and incidents in satire columns are fictional flavor. Year-on-year figures wait for an actual observation from the same month last year."});
    } else {
        const std::array reports{
            Story{in.rail_service_count>0,"desk.rail",NewsCategory::Rail,"鉄道月報。乗客だけでなく、余裕も運びたい。","Rail report: room to breathe is part of the service.","運行サービスの平均混雑率、待ち時間、輸送しきれなかった需要を掲載しました。路線ごとの偏りは鉄道情報で確認を。空席がある路線と積み残す路線を平均すると、問題まで平均的に見えてしまいます。","Review mean service load, waiting time and unmet demand below. Inspect individual routes: averaging an empty train with an overcrowded one does not give either passenger a better journey."},
            Story{true,"desk.housing",NewsCategory::Development,"住宅市場月報。地価と空室、同じ街の違う顔。","Housing report: prices and empty homes tell different stories.","住宅地のモデル地価と住宅容量・入居を掲載します。地価は地区単純平均の土地単価で、住宅売買価格や家賃ではありません。立地と供給を見比べると、次に塗るゾーンの意味が変わります。","Compare modeled residential land prices with housing capacity and occupancy. Price is an unweighted district average per square metre of land, not a house sale price or rent. Check location as well as supply."},
            Story{true,"desk.power",NewsCategory::Utilities,"電力月報。発電所の数より、届く電気。","Power report: electricity must arrive, not just exist.","供給可能量、送出量、需要、実際の供給量を掲載します。送出量には外部電源を含みます。設備に余裕があっても、線路ではなく送電線が途切れていれば届きません。","Available generation, dispatch including imports, demand and delivery are separate observations. Spare generating capacity cannot repair a disconnected power line."},
            Story{true,"desk.water",NewsCategory::Utilities,"上水月報。蛇口の向こう側を点検。","Water report: a look behind the tap.","給水可能量・需要・供給量と、配水量で重み付けした水質を掲載します。水が足りることと、きれいであることは別です。数字が悪ければ取水位置と配管を確認してください。","Supply, demand, delivery and delivery-weighted drinking-water quality are listed below. Enough water and clean water are different promises. Inspect intakes and pipes when either falls short."},
            Story{true,"desk.sewage",NewsCategory::Utilities,"下水月報。「流した後」は街の責任。","Sewage report: out of sight is still on the books.","発生量・処理量・未処理量を掲載しました。未処理下水は環境の流出負荷になります。処理能力と接続を増やし、取水地点と流下方向も確認してください。","Generation, treatment and untreated load are recorded below. Untreated sewage contributes to environmental runoff. Check treatment, connections and the position of downstream intakes."},
            Story{true,"desk.waste",NewsCategory::Utilities,"ごみ月報。都市が育つと、ごみも育つ。","Waste report: a growing city grows its rubbish too.","ごみ発生量と施設容量を人口相当のモデル単位で比較します。実トン数や収集車の配車実績ではありません。埋立と焼却は、用地・費用・周辺環境も見て選びましょう。","Waste and facility capacity use resident-equivalent model units, not measured tonnes or collection-truck trips. Compare land, cost and environmental effects when choosing disposal facilities."},
            Story{true,"desk.environment",NewsCategory::Civic,"環境月報。街のにぎわいと、暮らしの静けさ。","Environment report: a lively city needs livable homes.","大気・騒音は居住地区の人口加重平均です。指数はゲーム内の近似で、実測濃度やdBではありません。平均が低くても局地的な悪化は隠れるため、情報ビューで分布を確認してください。","Air and noise indices are population-weighted across inhabited districts. They are game approximations, not measured concentrations or dB. Inspect the maps: a low city average can hide a local hotspot."},
            Story{true,"desk.economy",NewsCategory::Economy,"雇用月報。求人と求職、すれ違っていませんか。","Jobs report: vacancies and jobseekers need a way to meet.","雇用枠・労働力・就業者を比較します。失業と人手不足は同時に起こりえます。住宅と職場の位置、通勤負担も一緒に確認しましょう。","Compare job capacity, workforce and employment. Unemployment and labor shortages can coexist. Look at where homes and workplaces are, and how difficult the journey is."},
            Story{true,"desk.civic",NewsCategory::Civic,"公共サービス月報。看板の先に、利用できる枠を。","Services report: capacity beyond the signboard.","医療と教育の地区平均充足率を掲載します。これは施設数ではなくサービスの供給指標です。予算・能力・届く範囲を見比べて不足地区へ対応しましょう。","Healthcare and education show district-average fulfillment, not building counts. Compare funding, capacity and reach before deciding where to add facilities."},
            Story{true,"desk.finance",NewsCategory::Finance,"財政月報。残高と黒字は別の話。","Budget report: cash is not the same as a surplus.","資金・前月経常収支・債務を掲載します。借入は残高を増やしますが、毎月稼ぐ力を増やしたとは限りません。将来の維持費まで含めて建設を選びましょう。","Cash, last month's recurring balance and debt appear below. Borrowing raises cash, not necessarily recurring earning power. Include future upkeep when choosing construction."}
        };
        for(std::size_t offset=0;offset<reports.size();++offset) {
            const auto& s=reports[(in.fiscal_period+offset)%reports.size()];
            if(s.eligible) {report(s);break;}
        }
        if(std::isfinite(value("railLoadYearChange")) && in.rail_service_count>0) {
            const double change=value("railLoadYearChange");
            publish_report(tick,"desk.rail.annual",NewsCategory::Rail,
                "Train load: "+number(std::abs(change)*100)+"% "+(change>=0?"higher":"lower")+" year on year",
                "Comparison uses observed mean service load in the same accounting month last year, not a full-year average. Percent change and percentage-point difference are different. Inspect route-level capacity before changing the timetable.",
                "電車の平均混雑率、前年同月比"+number(std::abs(change)*100)+"%"+(change>=0?"上昇。":"低下。"),
                "前年同月の観測値と比較しました。通年平均ではありません。増減率とパーセントポイント差を区別し、ダイヤを変える前に路線別の混雑を確認してください。");
        }
    }
    const double pop=value("population"),load=value("railLoad"),price=value("housingPriceYearChange"),air=value("air"),noise=value("noise");
    // Fictional street columns react to real city conditions, but never create
    // bogus crow counts, migrations or causal statistics in simulation data.
    const std::array columns{
        Story{air>.25&&in.rail_service_count>0,"column.environment.crows",NewsCategory::Event,"カラスの置き石が減少？「大気汚染が電車を守る」説、編集部で却下。","Fewer crow-stones? Desk rejects the 'pollution protects trains' theory.","架空の沿線通信員が『カラスも空気を嫌ったのでは』と投稿。編集部は、置き石件数もカラスの移住も計測していないとして見出しを差し戻しました。確かなのは下の汚染指数だけ。きれいな空気に反対する理由にはなりません。","A fictional trackside correspondent suggests the crows dislike the air. The desk has no stone-placing count or crow migration survey and rejects the causal claim. Only the pollution indices below are observations; this is no argument against clean air."},
        Story{price>.1,"column.housing.price",NewsCategory::Development,"住宅地価高騰。市民、隣町を発見。","Residential land prices soar. Citizens discover the next town.","架空の市民『地図を少し広げたら、希望がありました』。住宅そのものの売買価格ではなく、住宅地のモデル単価が前年同月より上昇しています。隣町への実際の転出を観測した記事ではありません。","A fictional resident reports finding hope by zooming out. The observed increase concerns modeled residential land prices, not house transactions. This column does not claim actual moves to a neighboring town."},
        Story{in.vacancy>.25,"column.housing.empty",NewsCategory::Development,"空室内覧会、来場者より部屋が多い。","Open-house tour finds more rooms than visitors.","架空の不動産担当者は『待ち時間ゼロ』と胸を張る。本当に待っているのは建物の方かもしれません。住宅空室率を見てから、次の住宅地を増やしましょう。","A fictional agent boasts of zero waiting time. The buildings may be doing the waiting. Check housing vacancy before opening another residential district."},
        Story{in.vacancy<.05&&pop>0,"column.housing.tight",NewsCategory::Development,"空き部屋争奪戦。間取り図にも行列。","Room hunters queue for the floor plan.","架空の住宅情報誌が『見つけたら深呼吸する前に相談を』と助言。実際の行列は未計測ですが、住宅モデルの空き率は低い状態です。需要と雇用アクセスを見ながら供給を検討しましょう。","A fictional housing magazine advises readers not to blink. Queues are not measured, but modeled vacancy is low. Compare demand and job access when adding supply."},
        Story{load>.85,"column.rail.crowded",NewsCategory::Rail,"満員電車、乗客同士の連帯感だけは最高水準。","Packed trains set a record for togetherness.","架空の乗客は『隣人との距離が近い街です』と苦笑い。社会的な絆は計測していません。増発・編成・経路のどこに制約があるか、鉄道情報で確認しましょう。","A fictional passenger praises the city's close-knit community, literally. Social bonding is not measured. Check whether frequency, formation or routing limits capacity."},
        Story{load<.25&&in.rail_service_count>0,"column.rail.seats",NewsCategory::Rail,"座れる鉄道、好評。経理部は別の顔。","Seats for everyone. Accounts asks a follow-up question.","架空の車掌『眺めのいい席を選べます』。余裕は快適さにつながりますが、路線ごとの需要と運行費も確認を。平均値だけで不採算と決めつける記事ではありません。","A fictional conductor offers a choice of views. Spare room is welcome; compare route demand and operating cost. A low mean load alone does not prove a route loses money."},
        Story{value("railWait")>10,"column.rail.wait",NewsCategory::Rail,"駅で小説を読み切る。次は続編を持参。","Passenger finishes a novel on the platform. Sequel packed next.","架空の読者からの投稿です。モデルの平均待ち時間が長くなっています。読書推進策にする前に、運行間隔を見直しましょう。","A fictional reader writes in. Modeled waiting time is high. Review headways before calling it a literacy program."},
        Story{in.maximum_road_volume_capacity>1,"column.transport.queue",NewsCategory::Transportation,"渋滞列、動かないランドマークに認定申請。","Traffic queue applies for landmark status.","架空の観光案内は『毎朝ほぼ同じ場所』と推薦。認定制度はありません。観測されているのは最混雑道路の容量超過です。旅客と貨物の分散先を探しましょう。","A fictional guide praises its dependable location. No landmark application exists. What is observed is an overloaded road; look for alternate passenger and freight routes."},
        Story{in.maximum_road_volume_capacity<.7&&pop>0,"column.transport.clear",NewsCategory::Transportation,"道路に余裕。市民、遅刻の新しい言い訳を募集。","Roads have room. Residents seek fresh excuses for lateness.","架空の掲示板が賑わっています。最混雑区間の負荷には余裕がありますが、全員の通勤時間が短いとは限りません。職住の配置も確認しましょう。","A fictional noticeboard is busy. The busiest road has spare capacity, but that does not mean every commute is short. Check home-to-job access too."},
        Story{in.labor_shortage>.12,"column.economy.workers",NewsCategory::Economy,"求人看板が求人看板を募集。人手不足、広告業にも。","Help-wanted signs seek help making help-wanted signs.","架空の商店会が大きな看板を発注。印刷物は増えても、働ける人口は増えません。住宅、移住条件、通勤経路を見比べましょう。","A fictional business association orders larger signs. More print does not create more workers. Compare housing, migration conditions and commuting."},
        Story{value("unemployment")>.12,"column.economy.unemployment",NewsCategory::Economy,"職探しの市民、まず職場までの道を探す。","Jobseekers look for a route to the job first.","架空の職業相談窓口より。仕事の数だけでなく、通える場所にあるかも大切です。失業率と雇用枠、交通情報を併せて確認してください。","A fictional jobs desk reminds us that reachable work matters. Compare unemployment, job capacity and transport instead of counting job slots alone."},
        Story{value("powerDemand")>0&&value("powerDelivered")<value("powerDemand")*.95,"column.power.dark",NewsCategory::Utilities,"節電標語だけが明るい。まず供給網の確認を。","The conservation poster is bright. The supply needs checking.","架空の町内掲示板にて。供給不足を気合いだけで解決する機能はありません。発電能力と送電の接続を確認しましょう。","A fictional neighborhood notice cannot power a home. Check available generation and network connections."},
        Story{value("waterQuality")<.9,"column.water.quality",NewsCategory::Utilities,"蛇口の水に個性は不要、と架空の料理研究会。","Fictional cooking club asks for water without personality.","これは味覚調査ではありません。給水量は足りていても、取水汚染が水質と健康に影響します。水質分布と取水位置を確認してください。","This is not a taste survey. Intake contamination can harm water quality and health even with enough supply. Inspect the pollution map and intakes."},
        Story{value("wasteGenerated")>value("wasteCapacity"),"column.waste.mountain",NewsCategory::Utilities,"ごみの山、観光課より先に成長。","Rubbish mountain grows faster than the tourism plan.","架空の観光課は『展望台にはしません』と回答。ごみのモデル処理容量が不足しています。実際のごみ山を生成・計測した記事ではありません。","A fictional tourism desk declines to add a viewing platform. Modeled waste capacity is insufficient; this is not a measurement of an actual rendered rubbish mountain."},
        Story{value("sewageUnhandled")>0,"column.sewage.downstream",NewsCategory::Utilities,"川下にも市民がいる。排水、住所を選ばず。","There are residents downstream too.","架空の川下町内会からの一言です。未処理下水は地形に沿う流出負荷になります。処理・接続と、水を汲む場所を確認しましょう。","A fictional downstream association sends a reminder. Untreated sewage adds runoff load. Inspect treatment, connections and intake locations."},
        Story{air>.25,"column.environment.laundry",NewsCategory::Civic,"洗濯物、外干し派が室内派に転向したという噂。","Rumor: outdoor laundry fans reconsider the indoors.","架空の生活欄です。洗濯物の汚れは計測していません。住宅地の大気汚染指数を見て、工場と住宅の風向関係を確認してください。","Fictional lifestyle notes; laundry dirt is not measured. Inspect residential air pollution and the wind direction between industry and homes."},
        Story{air<.05&&pop>0,"column.environment.clear",NewsCategory::Civic,"空気がきれい。深呼吸は追加料金なし。","Cleaner air. Deep breaths still free.","架空の街角広告より。平均汚染指数は低い状態ですが、局地的な発生源まで消えたとは限りません。良い配置を維持しましょう。","A fictional street advertisement celebrates low mean pollution. Local hotspots may still exist. Preserve good placement of homes and emitters."},
        Story{noise>.3,"column.environment.noise",NewsCategory::Civic,"目覚まし時計、幹線道路に仕事を奪われる。","Alarm clocks lose work to the arterial road.","架空の生活相談です。睡眠や時計の販売数は計測していませんが、住宅地の騒音指数は高めです。幹線・鉄道・施設との距離を見直してください。","A fictional advice letter: sleep and clock sales are not measured, but residential noise is high. Review distance from roads, rail and noisy facilities."},
        Story{in.healthcare_capacity<.75,"column.civic.health",NewsCategory::Civic,"待合室の雑誌に詳しくなる前に、医療枠を。","More treatment capacity, fewer magazine experts.","架空の投書欄です。病院の待ち人数を直接数えた記事ではありません。地区平均の医療充足率を手掛かりに、足りない地域へ対応してください。","Fictional letters, not a patient queue count. Use healthcare fulfillment to locate underserved areas."},
        Story{in.education_capacity>=.99&&pop>0,"column.civic.school",NewsCategory::Civic,"教室に余裕。『学校が遠い』の言い訳は個別審査。","Classroom capacity is healthy. Distance excuses reviewed separately.","架空の学級新聞から。市全体の平均が良くても、学校への距離や地区差は別問題です。教育の範囲と供給を確認しましょう。","From a fictional school paper. A healthy city average does not settle distance or district inequality. Inspect coverage and supply."},
        Story{in.last_month_balance<0,"column.finance.red",NewsCategory::Finance,"赤字の帳簿、文字色変更では黒字化せず。","Red ledger stays in deficit after font-color change.","架空の会計課が念のため確認しました。経常収支と手元資金は別物です。維持費、税収、返済を見直しましょう。","A fictional accounts team checked, just in case. Recurring balance and cash are different. Review upkeep, revenue and debt service."},
        Story{in.last_month_balance>0,"column.finance.surplus",NewsCategory::Finance,"黒字を確認。市長の建設指も準備運動。","Surplus confirmed. Mayor's building finger warms up.","架空の市役所観察記です。黒字は朗報ですが、新施設には来月以降の維持費があります。残高だけでなく収支の持続性も見てください。","Fictional city-hall notes. A surplus is good news; new facilities bring future upkeep. Look beyond the cash balance."},
        Story{value("officeVacancy")>.3,"column.economy.office",NewsCategory::Economy,"オフィスの会議室、予約競争だけ解消。","Office meeting-room booking crisis mysteriously solved.","架空の総務担当者は喜びきれない様子。オフィス雇用枠の空きが多い状態です。建物の床面積空室率とは別の指標なので、需要と雇用を確認してください。","A fictional administrator is not entirely pleased. Office job-capacity vacancy is high; it is not floor-space vacancy. Check demand and employment."},
        Story{in.commercial_activity>.8&&pop>0,"column.economy.shops",NewsCategory::Economy,"買い物帰りにもう一軒。架空の商店会、歓迎。","One more stop on the way home. Fictional shopkeepers approve.","商業活動の指標は強めです。架空の商店会の景気談話であり、店舗別売上や来店者数を取材した記事ではありません。交通と仕入れの余裕も確保しましょう。","Commercial activity is strong. This fictional association's comment is not a survey of individual shop sales or footfall. Keep transport and supply routes working."},
        Story{pop>=1000000,"column.city.big",NewsCategory::Milestone,"市内旅行、もう立派な遠出。","Across town now qualifies as a proper trip.","架空の旅行欄が市内特集を企画。都市が大きいほど、地区同士を結ぶ交通も重要です。人口の大きさだけでなく、移動とサービスの質も育てましょう。","A fictional travel desk plans a local feature. Larger cities need strong links between districts. Grow the quality of movement and services, not just the population counter."}
    };
    if(pop>0) for(std::size_t offset=0;offset<columns.size();++offset) {
        const auto i=(column_cursor_+offset)%columns.size();const auto& s=columns[i];
        const auto last=column_periods_.find(s.key);
        if(!s.eligible || (last!=column_periods_.end() && in.fiscal_period-last->second<6)) continue;
        report(s);column_periods_[s.key]=in.fiscal_period;column_cursor_=(i+1)%columns.size();break;
    }
    desk_observations_.push_back({in.fiscal_period,raw});
    if(desk_observations_.size()>13) desk_observations_.erase(desk_observations_.begin());
    current_facts_=raw;
}
} // namespace metroplex::ui

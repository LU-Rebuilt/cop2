#include "comparison.h"
#include "trace.h"
#include <array>
#include <string>

namespace cop2 {
namespace {
constexpr int side=512, width=3*side;
using Bytes=std::vector<std::uint8_t>;
struct Point { float x,y; };
using Color=std::array<int,3>;
constexpr Color orange{255,127,27}, white{246,247,250};

// Draw every indexed edge without a depth buffer. Max coverage keeps coincident
// edges the same brightness regardless of winding, indexing or triangle order.
struct Panel {
    Bytes& rgba;
    int offset;
    std::uint8_t* pixel(int x,int y) {return &rgba[4*(width*y+offset+x)];}
    void line(Point a,Point b,Color color,float weight) {
        bool vertical=std::abs(b.y-a.y)>std::abs(b.x-a.x);
        if(vertical) {std::swap(a.x,a.y);std::swap(b.x,b.y);}
        if(a.x>b.x) std::swap(a,b);
        const float dx=b.x-a.x,dy=b.y-a.y;
        const float slope=dx>0?dy/dx:0;
        const float scale=1/std::sqrt(1+slope*slope);
        for(int x=std::max(0,int(std::floor(a.x)));x<=std::min(side-1,int(std::ceil(b.x)));++x) {
            float y=a.y+slope*(x-a.x);
            float end=std::min({1.f,x-a.x+1,b.x-x+1});
            for(int j=std::max(0,int(std::floor(y))-1);j<=std::min(side-1,int(std::ceil(y))+1);++j) {
                float cov=end*sat(.5f+weight*.5f-std::abs(j-y)*scale);
                if(cov<=0) continue;
                auto p=vertical?pixel(j,x):pixel(x,j);
                for(int k=0;k<3;++k) p[k]=std::max(p[k],std::uint8_t(color[k]*cov+.5f));
            }
        }
    }
    std::size_t wire(const lu::brick::Lod& lod,const Frame& view,const Settings& s) {
        auto project=[&](Vec3 v) {
            auto p=v-view.origin;
            float z=dot(p,view.forward);
            float x=dot(p,view.right)/(z*dot(view.right,view.right));
            float y=dot(p,view.up)/(z*dot(view.up,view.up));
            if(!(z>0 && std::abs(x)<2 && std::abs(y)<2))
                throw std::runtime_error("comparison geometry outside original camera");
            return Point{(1+x)*side*.5f-.5f,(1-y)*side*.5f-.5f};
        };
        std::size_t count=0;
        for(const auto& m:lod) {
            for(std::size_t i=0;i<m.indices.size();i+=3) {
                check_cancel(s);
                auto vertex=[&](int j){return project(m.vertices.at(m.indices.at(i+j)).position);};
                auto a=vertex(0),b=vertex(1),c=vertex(2);
                line(a,b,orange,.65f);line(b,c,orange,.65f);line(c,a,orange,.65f);
                ++count;
            }
        }
        return count;
    }

    // Original stroke alphabet on a 5 x 7 grid. Each pair is x,y. Spaces lift the pen.
    static std::string_view glyph(char c) {
        switch(c) {
        case 'A':return "062046 1444";
        case 'B':return "06003041322303 2344453606";
        case 'C':return "4130100105163645";
        case 'D':return "06003041453606";
        case 'E':return "40000646 0333";
        case 'F':return "060040 0333";
        case 'G':return "41301001051636454323";
        case 'H':return "0006 0343 4046";
        case 'I':return "0040 2026 0646";
        case 'J':return "00404536160504";
        case 'K':return "0006 4004 1346";
        case 'L':return "000646";
        case 'M':return "0600234046";
        case 'N':return "06004640";
        case 'O':case '0':return "103041453616050110";
        case 'P':return "06003041423303";
        case 'Q':return "103041453616050110 2346";
        case 'R':return "06003041423303 2346";
        case 'S':return "413010010213334445361605";
        case 'T':return "0040 2026";
        case 'U':return "000516364540";
        case 'V':return "002640";
        case 'W':return "0016233640";
        case 'X':return "0046 4006";
        case 'Y':return "002340 2326";
        case 'Z':return "00400646";
        case '+':return "0343 2125";
        case '-':return "0343";
        case '1':return "112026 1636";
        case '2':return "01103041420646";
        case '3':return "004023334445361605";
        case '4':return "36300444";
        case '5':return "400003334445361605";
        case '6':return "4030120516364544331304";
        case '7':return "004016";
        case '8':return "13334241301001021304051636454433";
        case '9':return "0636454130100102133342";
        case '(':return "30121536";
        case ')':return "10323416";
        case '.':return "2626";
        case ',':return "2516";
        case '%':return "0640 0010120200 3444463634";
        default:return "";
        }
    }
    void caption(int x,int y,std::string_view label,Color color,float unit) {
        const int right=std::min(side,x+int(label.size()*unit*6)+6);
        for(int j=y-6;j<=y+6*unit+6;++j)
            for(int i=x-7;i<right;++i) {
                auto p=pixel(i,j);
                for(int k=0;k<3;++k) p[k]/=6;
                p[3]=255;
            }
        float pen=float(x);
        for(char c:label) {
            Point last{};
            bool down=false;
            auto g=glyph(c);
            for(std::size_t i=0;i<g.size();) {
                if(g[i]==' ') {++i;down=false;continue;}
                Point next{pen+unit*(g[i]-'0'),y+unit*(g[i+1]-'0')};
                if(down) line(last,next,color,1.5f);
                last=next;down=true;i+=2;
            }
            pen+=unit*6;
        }
    }
};
std::string number(std::size_t n) {
    auto t=std::to_string(n);
    for(int i=int(t.size())-3;i>0;i-=3) t.insert(i,",");
    return t;
}
}

std::vector<std::uint8_t> comparison_sheet(const lu::brick::Lod& original,
        const lu::brick::Lod& processed,const Frame& view,const Settings& settings,const Bytes& final,
        std::string_view bake_label) {
    Bytes sheet(width*side*4);
    for(int i=3;i<int(sheet.size());i+=4) sheet[i]=255;
    for(int y=0;y<side;++y)
        std::copy_n(final.data()+4*y*side,4*side,sheet.data()+4*(y*width+2*side));
    Panel left{sheet,0},middle{sheet,side},right{sheet,2*side};
    auto before=left.wire(original,view,settings),after=middle.wire(processed,view,settings);
    if(!before||after>before) throw std::invalid_argument("invalid comparison triangle counts");
    auto removed=before-after;
    auto pct=std::lround(10000.0*removed/before);
    auto percent=std::to_string(pct/100)+"."+(pct%100<10?"0":"")+std::to_string(pct%100)+"%";
    left.caption(15,14,"WIREFRAME (UNOPTIMIZED)",white,2);
    middle.caption(15,14,"WIREFRAME (OPTIMIZED)",white,2);
    if(!bake_label.empty()) middle.caption(15,39,bake_label.substr(0,46),orange,1.75f);
    right.caption(15,14,"FINAL",white,2);
    left.caption(15,486,number(before)+" TRIANGLES",white,1.75f);
    middle.caption(15,486,number(after)+" TRIANGLES",white,1.75f);
    middle.caption(15,463,number(removed)+" REMOVED  "+percent,orange,1.75f);
    for(int y=0;y<side;++y) for(int x:{side-1,2*side-1})
        for(int i=0;i<3;++i) sheet[4*(y*width+x)+i]=52;
    return sheet;
}
}

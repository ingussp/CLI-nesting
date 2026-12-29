// Included in bitmap_nesting.cpp after the raster mask and candidate types.
struct HolePocket {
  Polygon contour;
  Bounds bounds;
  // Source contours live in heap-owned rotation masks for the whole sheet.
  const Polygon* source{};
  int originX{},originY{};
};

struct HolePatternSearch {
  // One cursor per insert geometry and allowed-angle policy. Positions are
  // relative to the parent mask, so identical rotated parents share a plan.
  size_t pocket{},slot{};
  std::unordered_map<const Polygon*,std::vector<Candidate>> plans;
};

// Try larger groups first. These bounded proposals supplement the ordinary
// single-insert search and need not find the mathematical optimum.
std::vector<Candidate> makeHolePattern(const HolePocket& pocket,
    const std::vector<const RasterMask*>& masks,size_t copies,const Bounds& sheet,
    const Config& cfg,const SearchDeadline& deadline) {
  const auto& b=pocket.bounds;
  const double area=polygonMaterialArea(masks.front()->rotatedPart);
  const double available=polygonMaterialArea(pocket.contour);
  if(area<=0 || available<2*area-1e-8) return {};
  const double step=cfg.bitmapResolutionMm;
  const double x0=sheet.x+pocket.originX*step,y0=sheet.y+pocket.originY*step;
  const double cx=b.x+b.width/2,cy=b.y+b.height/2;
  Config local=cfg;
  local.sheetSpacing=cfg.holeSpacing;
  constexpr double tau=2*std::numbers::pi;
  const size_t angles=std::min<size_t>(4,masks.size());
  for(size_t n=std::min<size_t>(8,copies);n>=2;--n) {
    if(n*area>available+1e-8) continue;
    for(size_t a=0;a<angles;++a) {
      deadline.check();
      const size_t r=a*masks.size()/angles;
      const auto& m=*masks[r];
      const double w=m.rotatedBounds.width,h=m.rotatedBounds.height;
      if(w+2*cfg.holeSpacing>b.width || h+2*cfg.holeSpacing>b.height) continue;
      std::vector<Candidate> plan;
      std::vector<Polygon> placed;
      auto tryGroup=[&](auto origin) {
        plan.clear();placed.clear();
        for(size_t i=0;i<n;++i) {
          deadline.check();
          auto [x,y]=origin(i);
          const int px=int(std::round((x-x0)/step)),py=int(std::round((y-y0)/step));
          auto part=shiftPolygon(m.rotatedPart,{x0+px*step-m.minX,y0+py*step-m.minY,true});
          for(const auto& other:placed) if(violatesPartClearance(part,other,cfg)) return false;
          if(violatesSheetClearance(part,pocket.contour,local)) return false;
          placed.push_back(std::move(part));
          plan.push_back({px,py,r});
        }
        return true;
      };
      // Rectangular arrays, with the last row allowed to be incomplete.
      const double dx=std::ceil((w+cfg.spacing)/step)*step;
      const double dy=std::ceil((h+cfg.spacing)/step)*step;
      for(size_t cols=1;cols<=n;++cols) {
        const size_t rows=(n+cols-1)/cols;
        const double width=w+(cols-1)*dx,height=h+(rows-1)*dy;
        if(width+2*cfg.holeSpacing>b.width || height+2*cfg.holeSpacing>b.height) continue;
        if(tryGroup([&](size_t i) {
          return std::pair{cx-width/2+(i%cols)*dx,cy-height/2+(i/cols)*dy};
        })) return plan;
      }
      // Equally spaced centres keep the middle of a round opening clear.
      // Use the vertex mean, since the bounding box of an odd-sided regular
      // polygon is offset from its circumcentre.
      const auto& pts=m.rotatedPart.points;
      double mx=0,my=0;
      for(const auto& p:pts) {mx+=p.x;my+=p.y;}
      mx/=pts.size();my/=pts.size();
      double radius=0;
      for(const auto& p:pts) radius=std::max(radius,std::hypot(p.x-mx,p.y-my));
      const double outer=std::min(b.width,b.height)/2-cfg.holeSpacing-radius;
      if(outer<=0) continue;
      for(double scale:{1.0,0.96,1.04}) for(int phase=0;phase<4;++phase) {
        if(tryGroup([&](size_t i) {
          const double t=tau*(i+phase/4.0)/n;
          return std::pair{cx+outer*scale*std::cos(t)-(mx-m.minX),
                           cy+outer*scale*std::sin(t)-(my-m.minY)};
        })) return plan;
      }
    }
  }
  return {};
}

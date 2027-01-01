#include "../src/sdf_contours.hpp"
#include <cassert>

int main() {
	using namespace video::contours;
	constexpr int width = 160, height = 90;
	std::vector<float> grid(width*height);
	auto field = [&](double r, bool left = true) {
		for (int y = 0; y < height; ++y)
			for (int x = 0; x < width; ++x) {
				Vec p{(2.*x+1-width)/height, (2.*y+1-height)/height};
				double a = (p-Vec{-.5,0}).length() - r;
				double b = (p-Vec{.5,0}).length() - r;
				grid[y*width+x] = float(left ? std::min(a,b) : b);
			}
		return trace(grid,width,height,double(width)/height,0,0);
	};
	auto pair = field(.25);
	assert(pair.size()==2 && pair[0].closed && pair[1].closed);
	auto both = scene(pair,0,0,1,.5);
	assert(both.size()==2 && both.topology().rows[1].id==2);
	assert(both.find("index")->at(0)==0 && both.find("index")->at(1)==1);
	auto right = scene(pair,1,1,0,0);
	assert(right.size()==1 && right.topology().rows[0].id==2);
	auto middle = scene(pair,2,0,1,.5);
	assert(middle.size()==1);
	auto world = middle.world();
	const auto& path = middle.topology().library[0].paths[0];
	for (const auto& segment : path.segments)
		assert(std::abs(world[0](segment.end).length()-.25)<.002);
	assert(trace(grid,width,height,double(width)/height,0,2).empty());
	auto renumbered = scene(field(.25,false),0,0,0,0);
	assert(renumbered.size()==1 && renumbered.topology().rows[0].id==1);
	assert(renumbered.world()[0](Vec{}).x>.49);
	assert(field(.58).size()==1);
	assert(field(-.1).empty());
	auto open = trace({-1,-1,1,-1,-1,1,-1,1,1},3,3,1,0,0);
	assert(open.size()==1 && !open[0].closed && open[0].points.size()==4);
	auto saddle = trace({-2,1,1,-2},2,2,1,0,0);
	assert(saddle.size()==2 && saddle[0].points.back().x>0);
	auto other = trace({-1,2,2,-1},2,2,1,0,0);
	assert(other.size()==2 && other[0].points.back().x<0);
}

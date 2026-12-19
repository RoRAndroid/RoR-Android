#pragma once
#include <Ogre.h>
#include <string>
namespace Forests {
enum FadeTechnique { FADETECH_ALPHA = 0, FADETECH_GROW = 1, FADETECH_ALPHA_GROW = 2 };
enum GrassTechnique { GRASSTECH_QUAD = 0, GRASSTECH_CROSSQUADS = 1, GRASSTECH_SPRITE = 2 };
enum MapChannel { CHANNEL_RED = 0, CHANNEL_GREEN, CHANNEL_BLUE, CHANNEL_ALPHA, CHANNEL_COLOR };
enum MapFilter { MAPFILTER_NONE = 0, MAPFILTER_BILINEAR = 1 };
using TBounds = Ogre::TRect<float>;
class ColorMap {
public:
    static ColorMap* load(std::string const&, MapChannel = CHANNEL_COLOR) { return nullptr; }
    void setFilter(MapFilter) {}
    Ogre::PixelBox getPixelBox() { return Ogre::PixelBox(); }
    Ogre::uint32 getColorAt(Ogre::Real, Ogre::Real, TBounds const&) { return 0; }
    Ogre::uint32 getColorAt_PackedARGB(Ogre::Real, Ogre::Real, TBounds const&) { return 0; }
};
class PagedGeometry {};
class GeometryPage {};
class TreeLoader2D {};
class TreeLoader3D {};
class GrassLoader {};
class GrassLayer {};
}

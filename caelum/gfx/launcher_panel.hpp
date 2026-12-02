// Resolution-independent cut corners: a single translucent polygon behind the submenu.
#pragma once
#include <algorithm>
#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Decorator.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/Geometry.h>
#include <RmlUi/Core/Mesh.h>
#include <RmlUi/Core/RenderManager.h>

namespace launcher_panel {
class Beveled final : public Rml::Decorator {
public:
    Rml::DecoratorDataHandle GenerateElementData(Rml::Element* element,Rml::BoxArea area) const override {
        const auto box=element->GetRenderBox(area);
        const auto size=box.GetFillSize(),offset=box.GetFillOffset();
        const float cut=(std::min)({float(element->GetContext()->GetDimensions().y)*0.02f,size.x*0.5f,size.y*0.5f});
        const Rml::Vector2f corners[]={{cut,0},{size.x-cut,0},{size.x,cut},{size.x,size.y-cut},
                                      {size.x-cut,size.y},{cut,size.y},{0,size.y-cut},{0,cut}};
        const Rml::ColourbPremultiplied color(0,0,0,Rml::byte(128*element->GetComputedValues().opacity()));
        Rml::Mesh mesh;
        for(const auto& corner:corners)mesh.vertices.push_back({offset+corner,color,{0,0}});
        for(int i=1;i<7;i++)mesh.indices.insert(mesh.indices.end(),{0,i,i+1});
        return reinterpret_cast<Rml::DecoratorDataHandle>(new Rml::Geometry(element->GetRenderManager()->MakeGeometry(std::move(mesh))));
    }
    void ReleaseElementData(Rml::DecoratorDataHandle handle) const override {delete reinterpret_cast<Rml::Geometry*>(handle);}
    void RenderElement(Rml::Element* element,Rml::DecoratorDataHandle handle) const override {
        reinterpret_cast<Rml::Geometry*>(handle)->Render(element->GetAbsoluteOffset(Rml::BoxArea::Border));
    }
};
class Instancer final : public Rml::DecoratorInstancer {
public:
    Rml::SharedPtr<Rml::Decorator> InstanceDecorator(const Rml::String&,const Rml::PropertyDictionary&,
                                                   const Rml::DecoratorInstancerInterface&) override {
        return Rml::MakeShared<Beveled>();
    }
};
inline void register_decorator() {
    static Instancer instancer;
    Rml::Factory::RegisterDecoratorInstancer("bevel-panel",&instancer);
}
} // namespace launcher_panel

int main(int argc,char** argv){
    using namespace rdvk;
    off=argc>1&&std::string(argv[1])=="off";
    vk.vkCreateImage=mock_create;vk.vkGetImageMemoryRequirements=mock_require;
    vk.vkBindImageMemory=mock_bind;vk.vkCreateImageView=mock_view;
    vk.vkCmdPipelineBarrier=mock_barrier;vk.vkCmdCopyBufferToImage=mock_upload;vk.vkCmdCopyImage=mock_copy;
    vk.vkCmdCopyImageToBuffer=mock_readback;
    d3d::TEXTURE2D_DESC desc{2048,2048,1,1,87,{1,0},d3d::USAGE_DEFAULT,d3d::BIND_SHADER_RESOURCE,0,0};
    Texture* never=nullptr; font_creation_owner=0x1234;
    assert(create_texture(2,&desc,nullptr,&never)==d3d::HR_S_OK);
    assert(allocations==(off?1u:0u));
    assert(never->width==2048&&never->height==2048);
    Texture* t=nullptr;assert(create_texture(2,&desc,nullptr,&t)==d3d::HR_S_OK);
    const unsigned baseline=allocations;
    std::vector<uint32_t> expected(2048*2048);
    // Distinct RGB and nonzero alpha, repeated runs, literal/raw fallback and empty rows.
    for(unsigned y=2;y<2048;y+=3)for(unsigned x=0;x<2048;++x)
        expected[size_t(y)*2048+x]=(x<1200?0x01abcdefu:(x*0x1020305u)^y);
    if(off){
        assert(!t->font_store&&t->image);
        assert(!store_font_upload(t,0,nullptr,expected.data(),2048*4));
        d3d::SUBRESOURCE_DATA data{reinterpret_cast<uint64_t>(expected.data()),2048*4,0};
        g_ctx.upload_texture_initial(t,&data);
    }else{
        assert(!t->image&&t->font_store);
        assert(store_font_upload(t,0,nullptr,expected.data(),2048*4));
        // Padded unaligned source; rectangle includes old nonzero rows and last row/column.
        std::vector<uint8_t> patch(5*28+1,0xcd);
        d3d::BOX box{2043,2043,0,2048,2048,1};
        assert(store_font_upload(t,0,&box,patch.data()+1,28));
        for(unsigned y=0;y<5;++y)memcpy(expected.data()+size_t(y+2043)*2048+2043,patch.data()+1+y*28,20);
        assert(t->font_store->pixels()==expected);
        assert(t->font_store->bytes()<expected.size()*4);
        assert(allocations==baseline&&uploads==0&&views==0);
    }
    View* v=nullptr;assert(create_srv(t,nullptr,&v)==d3d::HR_S_OK);
    assert(v->view!=VK_NULL_HANDLE||!off);
    if(!off)assert(!v->view&&allocations==baseline); // CreateSRV is not demand
    g_ctx.set_srv(PS,0,v);
    assert(t->image&&v->view&&!t->font_store&&!t->font_pending);
    assert(contents.at(t->image)==expected);
    assert(t->layout(0,0)==VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    unsigned at=allocations,up=uploads,view_count=views;
    ensure_font_view(v);bind_font(t);realize_font(t,"repeat");
    assert(allocations==at&&uploads==up&&views==view_count);
    assert(view_of_type(v,VK_IMAGE_VIEW_TYPE_2D)==v->view);
    assert(view_of_type(v,VK_IMAGE_VIEW_TYPE_2D_ARRAY));
    assert(contents.at(t->image)==expected);
    // A partial UpdateSubresource after realization must reach the actual GPU update path.
    uint32_t one=0x3456789a;d3d::BOX single{2047,2047,0,2048,2048,1};
    g_ctx.update_subresource(t,0,&single,&one,4,4);expected.back()=one;
    assert(contents.at(t->image)==expected);
    d3d::MAPPED_SUBRESOURCE mapped{};
    assert(g_ctx.map(t,0,d3d::MAP_WRITE,0,&mapped)==d3d::HR_E_INVALIDARG);
    g_ctx.unmap(t,0); // DEFAULT font pages cannot legally be mapped; behavior remains exact.
    // CopyResource from an unrealized page forces exact upload before a GPU copy.
    Texture* copy_source=nullptr;assert(create_texture(2,&desc,nullptr,&copy_source)==d3d::HR_S_OK);
    if(!off)g_ctx.update_subresource(copy_source,0,nullptr,expected.data(),2048*4,0);
    else { d3d::SUBRESOURCE_DATA data{reinterpret_cast<uint64_t>(expected.data()),2048*4,0};g_ctx.upload_texture_initial(copy_source,&data); }
    g_ctx.copy_resource(t,copy_source);assert(contents.at(t->image)==expected&&!copy_source->font_store);
    // Staging Map/Unmap -> partial copy into an unrealized page stays in compressed CPU storage.
    Texture staging(Kind::Texture2D);staging.width=2048;staging.height=2048;staging.dxgi=87;
    staging.usage=d3d::USAGE_STAGING;staging.sub_pitch={8192};staging.sub_offset={0};
    std::vector<uint32_t> staged(expected);staging.linear_memory.mapped=reinterpret_cast<uint8_t*>(staged.data());
    staging.linear=(VkBuffer)2;staging.layouts={VK_IMAGE_LAYOUT_UNDEFINED};
    assert(g_ctx.map(&staging,0,d3d::MAP_WRITE,0,&mapped)==d3d::HR_S_OK);
    assert(mapped.pData==reinterpret_cast<uint64_t>(staged.data()));g_ctx.unmap(&staging,0);
    Texture* target=nullptr;assert(create_texture(2,&desc,nullptr,&target)==d3d::HR_S_OK);
    g_ctx.copy_resource(target,&staging);
    if(!off)assert(!target->image&&target->font_store->pixels()==expected);
    realize_font(target,"test-copy");assert(contents.at(target->image)==expected);
    staged.back()=0xabcdef01;
    g_ctx.copy_region(target,0,0,0,0,&staging,0,&single);
    expected.front()=staged.back();assert(contents.at(target->image).front()==expected.front());
    // Partial readback from a formerly deferred source never uses a null VkImage.
    readback_pixels=reinterpret_cast<uint8_t*>(staged.data());
    g_ctx.copy_region(&staging,0,0,0,0,target,0,&single);
    assert(staged.front()==contents.at(target->image).back());
    delete target;delete copy_source;
    // Partial CPU copy can leave a never-bound page entirely unrealized.
    if(!off) {
        unsigned count=allocations;
        g_ctx.copy_region(never,0,2047,2047,0,&staging,0,&single);
        assert(allocations==count&&!never->image&&never->font_store);
        assert(never->font_store->pixels().back()==staged.back());
    }
    // A second view after realization is immediate and contains the same image data.
    View* other=nullptr;assert(create_srv(t,nullptr,&other)==d3d::HR_S_OK&&other->view);
    // Identical descriptor outside font.cpp remains eager.
    font_creation_owner=0;Texture* art=nullptr;
    assert(create_texture(2,&desc,nullptr,&art)==d3d::HR_S_OK&&art->image&&!art->font_owner);
    // Never-bound page remains unallocated, even when another page is demanded.
    assert(off||(!never->image&&never->font_store));
    delete other;delete v;delete t;delete never;delete art;
    puts("PASS font production methods: lossless full/partial padded uploads, deferred SRV, first bind, view caches, semantic scope, never-bound, off switch, Map/UpdateSubresource/CopyResource/CopySubresourceRegion/readback");
}

// Compact context panel. Draw only when the player requests it.
if(Build.bCatalog)
{
    const float L=Mid-591;
    Box(FLinearColor(.008f,.029f,.028f,.992f),L,79,1182,600);
    Box(Accent,L,79,5,55);
    Box(Rule,L+371,103,1,550);
    const float Col=L+186;
    const bool Previewing=Build.bMoving || Build.PlanSlot || (Build.bActive && !Build.bSelecting && !Build.bMeasuring);
    Label(TEXT("创作工具"),Light,Col,123,30);
    const TCHAR* State=Build.bReadOnly?TEXT("只读恢复"):Build.bDirty?TEXT("未保存   /   F5 重试"):Build.IsHolding()?TEXT("手持中   ·   尚未保存"):
        Build.IsLoose()?TEXT("活动中   ·   尚未保存"):Build.bMeasuring?TEXT("两点测量"):Build.bSelecting&&!Build.bMoving?TEXT("选取中"):
        Previewing?TEXT("预览中"):TEXT("寝室");
    Box(Pine,L+40,151,292,38);
    Label(State,Build.bDirty?Red:Accent,Col,169,20);
    TArray<FString> Notes;
    if(Build.bReadOnly) Notes={TEXT("未开放编辑，原文件已保护"),TEXT("可以走动、缩放和观察")};
    else if(Build.bDirty) Notes={TEXT("本次修改尚未写入世界"),TEXT("F5    重试最后一次保存"),TEXT("收页后按 Esc 选择退出"),TEXT("保存后才能继续编辑")};
    else if(Build.IsLoose())
    {
        if(Build.IsHolding())Notes={TEXT("左键    放下这一件"),TEXT("贴近目标面，避开自身"),TEXT("手持时不能搭建、复制或踩踏")};
        else Notes={TEXT("瞄准活动件，左键拿起"),TEXT("放稳后瞄准它，Enter 复固"),TEXT("需要固定底面和合格姿态")};
        Notes.Add(TEXT("右键    原位还原"));
        Notes.Add(TEXT("R    脱困并还原"));
    }
    else if(Build.bMeasuring)Notes={TEXT("左键    取 A 和 B，再点重测"),TEXT("右键    清除两点"),TEXT("Esc 或 F3    返回"),TEXT("距离和轴差均为世界毫米")};
    else if(Build.bMoving || Build.PlanSlot)
    {
        if(Build.bMoving) Notes={TEXT("1 / 2 / 3    选位移轴"),TEXT("F4    输入有符号位移 mm"),TEXT("Tab 步长    滚轮或上下调整")};
        else Notes={TEXT("左键    每次建造一个副本"),TEXT("G    切换居中吸附")};
        Notes.Add(TEXT("Z 转向    H / Y 齐边"));
        if(Build.bMoving) Notes.Add(TEXT("左键    确认变换"));
        Notes.Add(TEXT("右键    退出预览"));
        Notes.Add(Build.EdgeLabel());
    }
    else if(Build.bSelecting)
    {
        Notes={TEXT("左键    选取或移出"),TEXT("M 变换    X 成组    U 解组"),TEXT("T    增减组员")};
        if(Build.SelectedGroup()) Notes.Add(TEXT("中键复制    P 存图纸 7–9"));
        if(Build.Selection.Num()==1) Notes.Add(TEXT("Enter    解除单件固定"));
        Notes.Add(TEXT("C    返回建造"));
    }
    else if(Build.bActive)
    {
        Notes={TEXT("1 / 2 / 3    X / Y / Z 轴"),TEXT("滚轮或上下调整    Tab 步长"),TEXT("F4 输入    F3 量距    V 看脚前"),
          TEXT("右键预选或取消    F 切换范围"),TEXT("Enter 取材    左放右收    中键取样"),TEXT("H / Y 齐边    Z 侧面顶齐"),
          Build.bSnap?TEXT("G 关闭居中    C 选取"):TEXT("G 开启居中    C 选取"),TEXT("P 保存规格    Delete 清空槽位"),TEXT("B    收起建造")};
    }
    else Notes={TEXT("WASD 移动    空格跳跃"),TEXT("按住 Q 缩小    E 恢复"),TEXT("L 半身    0 一成    R 复位"),TEXT("N 回正    左右键转 90°"),TEXT("I / O 与翻页键瞄准    . 微调"),TEXT("B    开始或退出建造"),TEXT("右键预选    F 切范围    Enter 取材"),TEXT("Esc    退出游戏")};
    for(int32 I=0;I<Notes.Num();++I)Label(*Notes[I],Light,Col,217+I*32,Notes[I].Len()>21?14:17);
    Box(Rule,L+32,509,307,1);
    if(!Build.bReadOnly && !Build.bDirty && !Build.IsLoose() && !Build.bMoving && !Build.bMeasuring && !Build.PlanSlot && !Build.Aligning())
    {
        Label(*(TEXT("Ctrl+Z    撤销   ")+Build.NextEdit(false)),Light,Col,537,17);
        Label(*(TEXT("Ctrl+Y    重做   ")+Build.NextEdit(true)),Soft,Col,570,17);
    }
    else Label(TEXT("当前暂缓撤销和重做"),Soft,Col,552,17);
    Label(TEXT("F2 或 Esc    收起此页"),Accent,Col,637,18);
    Label(TEXT("规格与图纸"),Light,L+477,116,24);
    Label(*FString::Printf(TEXT("木材  %lld mm³      可加  %d 件"),Build.BalanceMM3,Build.FreeCount()),Accent,L+920,116,19);
    Label(TEXT("槽位"),Soft,L+422,165,15);
    Label(TEXT("外形   X × Y × Z   /   mm"),Soft,L+676,165,15);
    Label(TEXT("实际用料  mm³"),Soft,L+904,165,15);
    Label(TEXT("最多可造"),Soft,L+1074,165,15);
    for(int32 Slot=4;Slot<=9;++Slot)
    {
        const auto Info=Build.Card(Slot);
        const float Y=208+69*(Slot-4);
        const bool Spec=Slot<7;
        Box(Rule,L+397,Y-34,750,1);
        Keycap(*FString::FromInt(Slot),L+422,Y,36,Build.PlanSlot==Slot);
        if(!Info.N){Label(Spec?TEXT("空规格"):TEXT("空图纸"),Soft,L+673,Y,17);continue;}
        if(!Spec)
        {
            // Isometric wire outlines in the saved orientation, using the true per-piece geometry.
            auto ProjectIso=[](FVector P){return FVector2D(P.X-P.Y,(P.X+P.Y)*.48-P.Z*1.13);};
            FVector2D Span=ProjectIso(Info.Bounds.GetSize()*FVector(1.,1.,-1.));
            const double ScaleIso=FMath::Min(75./(Info.Bounds.GetSize().X+Info.Bounds.GetSize().Y),52./Span.Y);
            for(const auto& P:Build.Plans.Slots[Slot-7].Parts)
            {
                const FVector C=FVector(double(P.X),double(P.Y),double(P.Z))/1.e6-Info.Bounds.GetCenter();
                FVector2D Corners[8];
                for(int I=0;I<8;++I)Corners[I]=FVector2D(L+496,Y)+ProjectIso(C+FVector(P.Size)*FVector((I&1)?.5:-.5,(I&2)?.5:-.5,(I&4)?.5:-.5))*ScaleIso;
                for(int I=0;I<8;++I)for(int J=1;J<=4;J*=2)if(!(I&J))
                {
                    const auto A=Corners[I]*double(S),B=Corners[I|J]*double(S);
                    DrawLine(A.X,A.Y,B.X,B.Y,(I&4)?Accent:Soft,1.f*S);
                }
            }
        }
        else Label(TEXT("规格"),Soft,L+497,Y,16);
        Label(*Info.Dims,Light,L+676,Y-10,Info.Dims.Len()>24?13:17);
        Label(*FString::Printf(TEXT("%d 件"),Info.N),Soft,L+676,Y+14,15);
        Label(*FString::Printf(TEXT("%lld"),Info.Cost),Light,L+904,Y,17);
        Label(*FString::Printf(TEXT("%d 份"),Info.Copies),Info.Copies?Green:Red,L+1074,Y-(Info.Limit.IsEmpty()?0:11),18);
        if(!Info.Limit.IsEmpty())Label(*Info.Limit,Red,L+1074,Y+14,14);
    }
    Box(Rule,L+397,589,750,1);
    Label(TEXT("收起后在普通建造按槽号调用   ·   方向按世界轴   ·   份数仅按用料和名额估算"),Soft,L+771,618,16);
    Label(TEXT("预览不扣料。确认时仍会检查触及、支撑和碰撞。槽位不随撤销改变。"),Soft,L+771,648,16);
    return;
}

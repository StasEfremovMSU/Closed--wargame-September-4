void AddOrcLimbs(FRegimentAncientFigure& Model, bool bProxy, bool bTroll,
    const FRegimentRiderTack* Tack = nullptr, double RideHeight = 0.0)
{
    using A = ERegimentFigureAnchor;
    for (double Side : {-1., 1.})
    {
        const A ShoulderAnchor = Side < 0 ? A::LeftShoulder : A::RightShoulder;
        const A ForearmAnchor = Side < 0 ? A::LeftForearm : A::RightForearm;
        const A ThighAnchor = Side < 0 ? A::LeftThigh : A::RightThigh;
        const A ShinAnchor = Side < 0 ? A::LeftShin : A::RightShin;
        const auto Along = [&](P Shape, M Surface, FVector From, FVector To,
            double Wide, double Thick, A Anchor)
        {
            Part(Model, Shape, Surface, (From + To) * .5, {Wide, Thick, FVector::Distance(From, To)},
                FRotationMatrix::MakeFromZ(To - From).Rotator());
            Model.Parts.Last().Anchor = Anchor;
        };

        // Stock skeletal meshes bind in a T-pose. Coordinates are normalized to the
        // dress frame so each overlay follows the same joint as its underlying limb.
        const FVector RiderOffset(Tack ? Tack->Seat.X : 0.0, 0, RideHeight);
        const FVector Shoulder = bProxy ? RiderOffset + FVector(3, Side * 26, 119) : FVector(-1.8, Side * 24.3, 107);
        const FVector Elbow = bProxy ? RiderOffset + FVector(13, Side * 29, 103) : FVector(.1, Side * 46.5, 105);
        const FVector Wrist = bProxy ? RiderOffset + FVector(17, Side * 29, 92) : FVector(0, Side * 70.9, 104.5);
        const FVector Upper = Elbow - Shoulder;
        const FVector Lower = Wrist - Elbow;
        Along(P::Ellipsoid, bTroll ? M::Green : M::OrcSkin, Shoulder - Upper * .38, Elbow + Upper * .43,
            bTroll ? 30. : 23., bTroll ? 34. : 26., ShoulderAnchor);
        Along(P::Frustum, bTroll ? M::Green : M::OrcSkin, Wrist + Lower * .04, Elbow - Lower * .27,
            bTroll ? 25. : 19., bTroll ? 27. : 22., ForearmAnchor);
        Along(P::Frustum, M::Leather, Wrist + Lower * .05, Elbow + Lower * .58,
            bTroll ? 27. : 21., bTroll ? 29. : 24., ForearmAnchor);

        const FVector Hip = Tack ? Tack->Seat + FVector(0, Side * 13, 0) :
            bProxy ? FVector(0, Side * 12.5, 64) : FVector(-.8, Side * 12.1, 53);
        FVector Knee = bProxy ? FVector(2, Side * 13, 35) : FVector(1.9, Side * 12.1, 31.2);
        FVector Ankle = bProxy ? FVector(1, Side * 13, 7) : FVector(-1.1, Side * 12.1, 6);
        if (Tack)
        {
            FVector Target = Tack->RightAnkle;
            Target.Y *= Side;
            const auto Leg = SolveRegimentLimb(Hip, Target, 39, 38, FVector::ForwardVector);
            Knee = Leg.Joint;
            Ankle = Leg.End;
        }
        const FVector Thigh = Knee - Hip;
        const FVector Shin = Ankle - Knee;
        Along(P::Frustum, bTroll ? M::Green : M::Dark, Knee + Thigh * .19, Hip - Thigh * .32,
            bTroll ? 29. : 24., bTroll ? 31. : 25., ThighAnchor);
        Along(P::Frustum, M::Leather, Ankle, Knee - Shin * .24,
            bTroll ? 26. : 21., bTroll ? 27. : 23., ShinAnchor);
        if (!bProxy)
        {
            const FVector Front = FVector::ForwardVector * (bTroll ? 11. : 9.);
            Part(Model, P::BeveledBlock, bTroll ? M::Dark : M::Iron, Knee + Shin * .485 + Front,
                {6., bTroll ? 16. : 13., Shin.Size() * .57},
                FRotationMatrix::MakeFromZX(Shin, FVector::ForwardVector).Rotator());
            Model.Parts.Last().Anchor = ShinAnchor;
        }
    }
}

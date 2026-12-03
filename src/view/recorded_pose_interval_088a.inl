// Fractional rigid motion along the screw relating two recorded world poses.
// Points in a rigidly attached cluster therefore follow the same arc. Exact
// keyframes are copied verbatim by the caller; this is display-only sampling.
struct RecordedPoseInterval088 {
    Vec3 axis, centre, axial, linear;
    double angle=0;
    bool stationary=true;
    RecordedPoseInterval088(const Mat4& from,const Mat4& to){
        if(std::equal(std::begin(from.m),std::end(from.m),std::begin(to.m)))return;
        stationary=false;
        const auto d=to*from.inverted();
        linear={d.m[12],d.m[13],d.m[14]};
        // Select the largest quaternion component for stability near 180 degrees.
        const double xx=d.m[0],yy=d.m[5],zz=d.m[10];
        Quat q;
        if(xx+yy+zz>0){
            const double s=2*std::sqrt(std::max(0.,1+xx+yy+zz));
            q={s*.25,(d.m[6]-d.m[9])/s,(d.m[8]-d.m[2])/s,(d.m[1]-d.m[4])/s};
        }else if(xx>=yy&&xx>=zz){
            const double s=2*std::sqrt(std::max(0.,1+xx-yy-zz));
            q={(d.m[6]-d.m[9])/s,s*.25,(d.m[4]+d.m[1])/s,(d.m[8]+d.m[2])/s};
        }else if(yy>=zz){
            const double s=2*std::sqrt(std::max(0.,1+yy-xx-zz));
            q={(d.m[8]-d.m[2])/s,(d.m[4]+d.m[1])/s,s*.25,(d.m[9]+d.m[6])/s};
        }else{
            const double s=2*std::sqrt(std::max(0.,1+zz-xx-yy));
            q={(d.m[1]-d.m[4])/s,(d.m[8]+d.m[2])/s,(d.m[9]+d.m[6])/s,s*.25};
        }
        q.normalize();if(q.w<0)q={-q.w,-q.x,-q.y,-q.z};
        Vec3 vector{q.x,q.y,q.z};const double sine=vector.len();
        if(sine<1e-8)return;
        axis=vector/sine;angle=2*std::atan2(sine,q.w);
        axial=axis*axis.dot(linear);
        const auto perpendicular=linear-axial;
        centre=(perpendicular+axis.cross(perpendicular)*(q.w/sine))*.5;
    }
    Mat4 sample(const Mat4& from,double u)const{
        if(stationary)return from;
        if(angle==0)return Mat4::translation(linear*u)*from;
        const auto rotation=Mat4::axisAngle(axis,angle*u);
        return Mat4::translation(centre-rotation.transformDir(centre)+axial*u)*rotation*from;
    }
};
